#include "Material/ImageOps.h"

#include <cstdint>
#include <ostream>

#include <doctest/doctest.h>

using namespace Glassier;

namespace {

Image OnePixel(float r, float g, float b, float a) {
    Image image = Image::Make(1, 1);
    float* p = image.Pixel(0, 0);
    p[0] = r;
    p[1] = g;
    p[2] = b;
    p[3] = a;
    return image;
}

} // namespace

TEST_CASE("CompositeOver: an opaque source replaces the destination") {
    Image dst = OnePixel(0.1f, 0.2f, 0.3f, 1.0f);
    CompositeOver(dst, OnePixel(0.9f, 0.8f, 0.7f, 1.0f), 0, 0);
    const float* p = dst.Pixel(0, 0);
    CHECK(p[0] == doctest::Approx(0.9f));
    CHECK(p[1] == doctest::Approx(0.8f));
    CHECK(p[2] == doctest::Approx(0.7f));
    CHECK(p[3] == doctest::Approx(1.0f));
}

TEST_CASE("CompositeOver: a transparent source leaves the destination") {
    Image dst = OnePixel(0.1f, 0.2f, 0.3f, 0.4f);
    CompositeOver(dst, OnePixel(0.0f, 0.0f, 0.0f, 0.0f), 0, 0);
    const float* p = dst.Pixel(0, 0);
    CHECK(p[0] == doctest::Approx(0.1f));
    CHECK(p[1] == doctest::Approx(0.2f));
    CHECK(p[2] == doctest::Approx(0.3f));
    CHECK(p[3] == doctest::Approx(0.4f));
}

TEST_CASE("CompositeOver: half-covered red over opaque blue") {
    Image dst = OnePixel(0.0f, 0.0f, 1.0f, 1.0f);
    CompositeOver(dst, OnePixel(0.5f, 0.0f, 0.0f, 0.5f), 0, 0);
    const float* p = dst.Pixel(0, 0);
    CHECK(p[0] == doctest::Approx(0.5f));
    CHECK(p[1] == doctest::Approx(0.0f));
    CHECK(p[2] == doctest::Approx(0.5f));
    CHECK(p[3] == doctest::Approx(1.0f));
}

TEST_CASE("CompositeOver: clipped to the destination, negative offsets included") {
    Image dst = Image::Make(2, 2);
    Image src = Image::Make(2, 2);
    for (float& value : src.rgba) {
        value = 1.0f;
    }
    CompositeOver(dst, src, 1, 1);
    CHECK(dst.Pixel(0, 0)[3] == 0.0f);
    CHECK(dst.Pixel(1, 0)[3] == 0.0f);
    CHECK(dst.Pixel(0, 1)[3] == 0.0f);
    CHECK(dst.Pixel(1, 1)[3] == 1.0f);

    Image other = Image::Make(2, 2);
    CompositeOver(other, src, -1, -1);
    CHECK(other.Pixel(0, 0)[3] == 1.0f);
    CHECK(other.Pixel(1, 0)[3] == 0.0f);
    CHECK(other.Pixel(0, 1)[3] == 0.0f);

    Image far = Image::Make(2, 2);
    CompositeOver(far, src, 5, 5);
    CompositeOver(far, src, -5, -5);
    for (const float value : far.rgba) {
        CHECK(value == 0.0f);
    }
}

TEST_CASE("ToLinearPremultiplied: sRGB decode applies to the straight colour") {
    // Straight encoded 0.5 at alpha 0.5, stored premultiplied as 0.25.
    // decode(0.5) = 0.2140411 is the public sRGB value (IEC 61966-2-1).
    const Image linear = ToLinearPremultiplied(OnePixel(0.25f, 0.25f, 0.25f, 0.5f));
    const float* p = linear.Pixel(0, 0);
    CHECK(p[0] == doctest::Approx(0.5f * 0.2140411f).epsilon(1e-6));
    CHECK(p[1] == doctest::Approx(0.5f * 0.2140411f).epsilon(1e-6));
    CHECK(p[2] == doctest::Approx(0.5f * 0.2140411f).epsilon(1e-6));
    CHECK(p[3] == 0.5f);
}

TEST_CASE("ToLinearPremultiplied: alpha 0 gives zero, opaque 1.0 stays 1.0") {
    const Image clear = ToLinearPremultiplied(OnePixel(0.0f, 0.0f, 0.0f, 0.0f));
    for (const float value : clear.rgba) {
        CHECK(value == 0.0f);
    }
    const Image white = ToLinearPremultiplied(OnePixel(1.0f, 1.0f, 1.0f, 1.0f));
    CHECK(white.Pixel(0, 0)[0] == doctest::Approx(1.0f));
    CHECK(white.Pixel(0, 0)[3] == 1.0f);
}

TEST_CASE("ToHalfFloatRgba: IEEE 754 binary16 values") {
    const Image image = OnePixel(1.0f, 0.5f, 0.0f, 2.0f);
    const std::vector<std::uint16_t> half = ToHalfFloatRgba(image);
    REQUIRE(half.size() == 4);
    CHECK(half[0] == 0x3C00);
    CHECK(half[1] == 0x3800);
    CHECK(half[2] == 0x0000);
    CHECK(half[3] == 0x4000);

    const std::vector<std::uint16_t> largest = ToHalfFloatRgba(OnePixel(65504.0f, 0.0f, 0.0f, 0.0f));
    CHECK(largest[0] == 0x7BFF);
}

TEST_CASE("ToHalfFloatRgba: rounds to nearest even") {
    // 1 + 2^-11 is halfway between 1.0 (0x3C00) and 1 + 2^-10 (0x3C01): ties to even gives 0x3C00.
    // 1 + 3 * 2^-11 is halfway between 0x3C01 and 0x3C02: ties to even gives 0x3C02.
    const std::vector<std::uint16_t> half =
        ToHalfFloatRgba(OnePixel(1.0f + 0.00048828125f, 1.0f + 3.0f * 0.00048828125f, 0.0f, 0.0f));
    CHECK(half[0] == 0x3C00);
    CHECK(half[1] == 0x3C02);
}

TEST_CASE("ToHalfFloatRgba: subnormals, negative zero and overflow") {
    // Smallest positive subnormal half is 2^-24 = 0x0001.
    const std::vector<std::uint16_t> half =
        ToHalfFloatRgba(OnePixel(5.9604644775390625e-8f, -1.0f, 70000.0f, 0.0f));
    CHECK(half[0] == 0x0001);
    CHECK(half[1] == 0xBC00);
    CHECK(half[2] == 0x7C00);
}

TEST_CASE("ResizeBilinear: factor 1 is identity, factor 2 doubles the size") {
    Image image = Image::Make(2, 1);
    image.Pixel(0, 0)[0] = 0.0f;
    image.Pixel(0, 0)[3] = 1.0f;
    image.Pixel(1, 0)[0] = 1.0f;
    image.Pixel(1, 0)[3] = 1.0f;

    const Image same = ResizeBilinear(image, 1.0);
    CHECK(same.width == 2);
    CHECK(same.height == 1);
    CHECK(same.rgba == image.rgba);

    const Image big = ResizeBilinear(image, 2.0);
    CHECK(big.width == 4);
    CHECK(big.height == 2);
    // Pixel centres: the output centre 0.5 / 2 -> input -0.25 clamps to the edge; 1.5 / 2 -> 0.25 blends.
    CHECK(big.Pixel(0, 0)[0] == doctest::Approx(0.0f));
    CHECK(big.Pixel(1, 0)[0] == doctest::Approx(0.25f));
    CHECK(big.Pixel(2, 0)[0] == doctest::Approx(0.75f));
    CHECK(big.Pixel(3, 0)[0] == doctest::Approx(1.0f));
}

TEST_CASE("ResizeBilinear: half size of a constant image stays constant") {
    Image image = Image::Make(4, 4);
    for (int i = 0; i < 16; ++i) {
        image.rgba[4 * i + 0] = 0.25f;
        image.rgba[4 * i + 3] = 0.5f;
    }
    const Image small = ResizeBilinear(image, 0.5);
    CHECK(small.width == 2);
    CHECK(small.height == 2);
    for (int i = 0; i < 4; ++i) {
        CHECK(small.rgba[4 * i + 0] == doctest::Approx(0.25f));
        CHECK(small.rgba[4 * i + 3] == doctest::Approx(0.5f));
    }
}

TEST_CASE("ToHalfFloatLinearPremultiplied in bands: the bits of the one-pass conversion for any number of bands") {
    // Rows of runs and of single pixels, partly transparent, on an odd height, so bands split runs and leave a short last band.
    Image image = Image::Make(37, 23);
    std::uint32_t seed = 12345u;
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            seed = seed * 1664525u + 1013904223u;
            float* p = image.Pixel(x, y);
            if ((x % 7) > 2) {
                const float* q = image.Pixel(x - 1, y);
                p[0] = q[0], p[1] = q[1], p[2] = q[2], p[3] = q[3];
                continue;
            }
            const float a = (seed >> 28) == 0 ? 0.0f : static_cast<float>((seed >> 8) & 255u) / 255.0f;
            p[0] = a * static_cast<float>((seed >> 4) & 255u) / 255.0f;
            p[1] = a * static_cast<float>((seed >> 12) & 255u) / 255.0f;
            p[2] = a * static_cast<float>((seed >> 20) & 255u) / 255.0f;
            p[3] = a;
        }
    }
    std::vector<std::uint16_t> expected(image.rgba.size());
    ToHalfFloatLinearPremultiplied(image, expected.data());
    for (int bands : {1, 2, 3, 4, 7, 16, 23, 40}) {
        std::vector<std::uint16_t> banded(image.rgba.size(), 0xFFFFu);
        ToHalfFloatLinearPremultipliedInBands(image, banded.data(), bands);
        CHECK_MESSAGE(banded == expected, "bands ", bands);
    }
    // A rectangle of the image alone, row by row, is the whole image's conversion over that rectangle, in any number of bands.
    struct Region {
        int x, y, w, h;
    };
    for (const Region r : {Region{0, 0, 37, 23}, Region{5, 3, 11, 9}, Region{36, 22, 1, 1}, Region{0, 7, 37, 1}, Region{4, 0, 3, 23}}) {
        for (int bands : {1, 3, 8}) {
            std::vector<std::uint16_t> part(4 * static_cast<std::size_t>(r.w) * static_cast<std::size_t>(r.h), 0xFFFFu);
            ToHalfFloatLinearPremultipliedRegion(image, r.x, r.y, r.w, r.h, part.data(), bands);
            bool same = true;
            for (int y = 0; y < r.h; ++y)
                for (int i = 0; i < 4 * r.w; ++i)
                    same = same && part[4 * static_cast<std::size_t>(y * r.w) + static_cast<std::size_t>(i)] ==
                                       expected[4 * static_cast<std::size_t>((r.y + y) * image.width + r.x) + static_cast<std::size_t>(i)];
            CHECK_MESSAGE(same, "region ", r.x, ",", r.y, " ", r.w, "x", r.h, " bands ", bands);
        }
    }
}
