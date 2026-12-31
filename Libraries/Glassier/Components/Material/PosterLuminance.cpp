#include <Glassier/Components/PosterLuminance.h>

#include <algorithm>
#include <cmath>

namespace Glassier::Components {

// The picture rendered into 8 bits a channel, clamped, then NUStandardLuminanceColorMatrix's luminance row scaled by 1024 and rounded,
// divided by 1024 (vImageMatrixMultiply_ARGB8888's divisor).
//@re D NeutrinoCore -[NUHistogramCalculator _computeHistogramForBufferBGRA8:]
LumaPlane LumaOf(const Image& image) {
    LumaPlane plane{image.width, image.height, {}};
    plane.y.resize(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height));
    const auto byte = [](float v) { return static_cast<int>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
    for (std::size_t i = 0; i < plane.y.size(); ++i) {
        const float* const p = &image.rgba[i * 4];
        plane.y[i] = static_cast<std::uint8_t>(std::min(255, (306 * byte(p[0]) + 601 * byte(p[1]) + 117 * byte(p[2])) / 1024));
    }
    return plane;
}

// The first bin whose running count reaches llround(p N), and the place of p N inside it.
//@re D NeutrinoCore -[NUHistogram percentile:]
double HistogramPercentile(const std::array<std::uint32_t, 256>& bins, double p) {
    constexpr double width = 1.0 / 256.0;
    std::uint64_t total = 0;
    for (const std::uint32_t count : bins) total += count;
    const double wanted = p * static_cast<double>(total);
    const std::uint64_t target = static_cast<std::uint64_t>(std::llround(wanted));
    std::uint64_t before = 0;
    for (std::size_t i = 0; i < 256; ++i) {
        if (bins[i] != 0 && before + bins[i] >= target) return i * width - (static_cast<double>(before) - wanted) / bins[i] * width;
        before += bins[i];
    }
    return 1.0;
}

// The clock area cut to the image, scaled uniformly to the pixel count's target when larger (sampled linearly, Core Image's
// affine default), and the luminance histogram's median.
//@re D PhotoImaging -[PIParallaxLuminanceCalculator calculateLuminanceValuesForImage:renderer:error:]
std::optional<double> MedianLuminance(const LumaPlane& plane, const Rect& region) {
    const double x0 = std::max(region.x, 0.0), y0 = std::max(region.y, 0.0);
    const double x1 = std::min(region.x + region.width, static_cast<double>(plane.width));
    const double y1 = std::min(region.y + region.height, static_cast<double>(plane.height));
    const int left = static_cast<int>(std::floor(x0)), top = static_cast<int>(std::floor(y0));
    const int w = static_cast<int>(std::ceil(x1)) - left, h = static_cast<int>(std::ceil(y1)) - top;
    if (w <= 0 || h <= 0) return std::nullopt;
    const double s = std::min(1.0, std::sqrt(LuminancePixelCount / (static_cast<double>(w) * h)));
    const int ow = std::max(1, static_cast<int>(std::lround(w * s))), oh = std::max(1, static_cast<int>(std::lround(h * s)));
    std::array<std::uint32_t, 256> bins{};
    const auto at = [&](int x, int y) { return static_cast<double>(plane.y[static_cast<std::size_t>(y) * plane.width + x]); };
    for (int oy = 0; oy < oh; ++oy) {
        const double sy = std::clamp((oy + 0.5) * h / oh - 0.5, 0.0, h - 1.0);
        const int ya = top + static_cast<int>(sy), yb = std::min(ya + 1, top + h - 1);
        const double fy = sy - std::floor(sy);
        for (int ox = 0; ox < ow; ++ox) {
            const double sx = std::clamp((ox + 0.5) * w / ow - 0.5, 0.0, w - 1.0);
            const int xa = left + static_cast<int>(sx), xb = std::min(xa + 1, left + w - 1);
            const double fx = sx - std::floor(sx);
            const double v = (at(xa, ya) * (1 - fx) + at(xb, ya) * fx) * (1 - fy) + (at(xa, yb) * (1 - fx) + at(xb, yb) * fx) * fy;
            ++bins[static_cast<std::size_t>(std::lround(v))];
        }
    }
    return HistogramPercentile(bins, 0.5);
}

} // namespace Glassier::Components
