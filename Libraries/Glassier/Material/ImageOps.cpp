#include "Material/ImageOps.h"

#include <Glassier/Runtime/Parallel.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <thread>
#include <vector>

namespace Glassier {

//@own: shared image operation, no Apple counterpart (O15, O21)
void CompositeOver(Image& dst, const Image& src, int x, int y) {
    const int x0 = std::max(0, x);
    const int y0 = std::max(0, y);
    const int x1 = std::min(dst.width, x + src.width);
    const int y1 = std::min(dst.height, y + src.height);
    if (x1 <= x0 || y1 <= y0) return;
    // The rows in bands on the pool's threads (a snapshot's content over its body is 30 MB of floats); each pixel is the same.
    const std::size_t pixels = static_cast<std::size_t>(x1 - x0) * static_cast<std::size_t>(y1 - y0);
    const int bands = static_cast<int>(std::clamp<std::size_t>(pixels / 65536, 1, static_cast<std::size_t>(std::min(y1 - y0, ParallelWidth()))));
    const int rows = (y1 - y0 + bands - 1) / bands;
    ParallelBands(bands, [&](int band) {
        for (int dy = y0 + band * rows; dy < std::min(y1, y0 + (band + 1) * rows); ++dy) {
            for (int dx = x0; dx < x1; ++dx) {
                const float* s = src.Pixel(dx - x, dy - y);
                float* d = dst.Pixel(dx, dy);
                const float inverse = 1.0f - s[3];
                for (int c = 0; c < 4; ++c) {
                    d[c] = s[c] + d[c] * inverse;
                }
            }
        }
    });
}

namespace {

//@own: IEC 61966-2-1 sRGB decode, public curve
float DecodeSrgb(float value) {
    if (value <= 0.04045f) {
        return value / 12.92f;
    }
    return std::pow((value + 0.055f) / 1.055f, 2.4f);
}

//@own: IEEE 754 binary16 conversion, round to nearest even
std::uint16_t ToHalf(float value) {
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    const std::uint32_t sign = (bits >> 16) & 0x8000u;
    const std::uint32_t magnitude = bits & 0x7FFFFFFFu;
    if (magnitude >= 0x7F800000u) {
        // Infinity or NaN; a NaN keeps a nonzero mantissa.
        const bool nan = magnitude > 0x7F800000u;
        return static_cast<std::uint16_t>(sign | 0x7C00u | (nan ? 0x0200u : 0u));
    }
    if (magnitude >= 0x477FF000u) {
        // Rounds to or past 65520: overflow to infinity.
        return static_cast<std::uint16_t>(sign | 0x7C00u);
    }
    if (magnitude < 0x38800000u) {
        // Below the smallest normal half (2^-14): subnormal or zero.
        if (magnitude < 0x33000000u) {
            // Below 2^-25 (half of the smallest subnormal) rounds to zero.
            return static_cast<std::uint16_t>(sign);
        }
        const int exponent = static_cast<int>(magnitude >> 23);
        const std::uint32_t mantissa = (magnitude & 0x007FFFFFu) | 0x00800000u;
        const int shift = 126 - exponent; // 14 to 24
        std::uint32_t half = mantissa >> shift;
        const std::uint32_t remainder = mantissa & ((1u << shift) - 1u);
        const std::uint32_t halfway = 1u << (shift - 1);
        if (remainder > halfway || (remainder == halfway && (half & 1u))) {
            ++half;
        }
        return static_cast<std::uint16_t>(sign | half);
    }
    // Normal: rebias the exponent (127 to 15) and keep 10 mantissa bits.
    std::uint32_t half = (magnitude - 0x38000000u) >> 13;
    const std::uint32_t remainder = magnitude & 0x1FFFu;
    if (remainder > 0x1000u || (remainder == 0x1000u && (half & 1u))) {
        ++half; // a carry into the exponent is correct
    }
    return static_cast<std::uint16_t>(sign | half);
}

} // namespace

//@own: working-space conversion for the present (O5)
Image ToLinearPremultiplied(const Image& image) {
    Image out = Image::Make(image.width, image.height);
    const std::size_t count = static_cast<std::size_t>(image.width) * image.height;
    for (std::size_t i = 0; i < count; ++i) {
        const float* s = image.rgba.data() + 4 * i;
        float* d = out.rgba.data() + 4 * i;
        const float alpha = s[3];
        if (alpha > 0.0f) {
            for (int c = 0; c < 3; ++c) {
                d[c] = DecodeSrgb(s[c] / alpha) * alpha;
            }
        }
        d[3] = alpha;
    }
    return out;
}

//@own: half-float packing for the present (O5)
std::vector<std::uint16_t> ToHalfFloatRgba(const Image& image) {
    std::vector<std::uint16_t> out(image.rgba.size());
    for (std::size_t i = 0; i < image.rgba.size(); ++i) {
        out[i] = ToHalf(image.rgba[i]);
    }
    return out;
}

namespace {

//@own: the present's conversion of `count` pixels in one pass; every pixel is the two-pass result, a run of equal pixels converts once
void ToHalfFloatLinearPremultipliedPixels(const float* rgba, std::size_t count, std::uint16_t* out) {
    std::uint16_t last[4]{};
    for (std::size_t i = 0; i < count; ++i) {
        const float* s = rgba + 4 * i;
        if (i == 0 || std::memcmp(s, s - 4, 4 * sizeof(float)) != 0) {
            float d[4]{};
            const float alpha = s[3];
            if (alpha > 0.0f) {
                for (int c = 0; c < 3; ++c) {
                    d[c] = DecodeSrgb(s[c] / alpha) * alpha;
                }
            }
            d[3] = alpha;
            for (int c = 0; c < 4; ++c) {
                last[c] = ToHalf(d[c]);
            }
        }
        std::uint16_t* o = out + 4 * i;
        o[0] = last[0];
        o[1] = last[1];
        o[2] = last[2];
        o[3] = last[3];
    }
}

} // namespace

//@own: the present's conversion in one pass (ToHalfFloatLinearPremultipliedPixels over the whole image)
void ToHalfFloatLinearPremultiplied(const Image& image, std::uint16_t* out) {
    ToHalfFloatLinearPremultipliedPixels(image.rgba.data(), static_cast<std::size_t>(image.width) * image.height, out);
}

//@own: the present's conversion with the rows in bands converted on threads at the same time; each pixel is converted by the same function, so the bits are the one-pass conversion's
void ToHalfFloatLinearPremultipliedInBands(const Image& image, std::uint16_t* out, int bands) {
    const int height = image.height;
    const int count = std::clamp(bands, 1, std::max(height, 1));
    const int rows = (height + count - 1) / std::max(count, 1);
    const std::size_t width = static_cast<std::size_t>(image.width);
    const auto band = [&](int index) {
        const int first = index * rows, end = std::min(height, first + rows);
        if (end <= first) return;
        const std::size_t offset = 4 * width * static_cast<std::size_t>(first);
        ToHalfFloatLinearPremultipliedPixels(image.rgba.data() + offset, width * static_cast<std::size_t>(end - first), out + offset);
    };
    ParallelBands(count, band);
}

//@own: the present's conversion of a rectangle of the image, its rows in bands converted on threads at the same time; each pixel is converted by the same function, so the bits are the whole image's conversion there
void ToHalfFloatLinearPremultipliedRegion(const Image& image, int x, int y, int width, int height, std::uint16_t* out, int bands) {
    if (width <= 0 || height <= 0) return;
    const int count = std::clamp(bands, 1, height);
    const int rows = (height + count - 1) / count;
    const std::size_t w = static_cast<std::size_t>(width);
    const auto band = [&](int index) {
        const int first = index * rows, end = std::min(height, first + rows);
        for (int row = first; row < end; ++row)
            ToHalfFloatLinearPremultipliedPixels(image.Pixel(x, y + row), w, out + 4 * w * static_cast<std::size_t>(row));
    };
    ParallelBands(count, band);
}

//@own: fractional-scale resampling of the 2x bitmap (O20)
Image ResizeBilinear(const Image& image, double factor) {
    const int width = static_cast<int>(std::lround(image.width * factor));
    const int height = static_cast<int>(std::lround(image.height * factor));
    Image out = Image::Make(width, height);
    if (image.width == 0 || image.height == 0) {
        return out;
    }
    for (int y = 0; y < height; ++y) {
        const double sy = std::clamp((y + 0.5) / factor - 0.5, 0.0, static_cast<double>(image.height - 1));
        const int y0 = static_cast<int>(std::floor(sy));
        const int y1 = std::min(y0 + 1, image.height - 1);
        const float fy = static_cast<float>(sy - y0);
        for (int x = 0; x < width; ++x) {
            const double sx = std::clamp((x + 0.5) / factor - 0.5, 0.0, static_cast<double>(image.width - 1));
            const int x0 = static_cast<int>(std::floor(sx));
            const int x1 = std::min(x0 + 1, image.width - 1);
            const float fx = static_cast<float>(sx - x0);
            const float* p00 = image.Pixel(x0, y0);
            const float* p10 = image.Pixel(x1, y0);
            const float* p01 = image.Pixel(x0, y1);
            const float* p11 = image.Pixel(x1, y1);
            float* d = out.Pixel(x, y);
            for (int c = 0; c < 4; ++c) {
                const float top = p00[c] + (p10[c] - p00[c]) * fx;
                const float bottom = p01[c] + (p11[c] - p01[c]) * fx;
                d[c] = top + (bottom - top) * fy;
            }
        }
    }
    return out;
}

} // namespace Glassier
