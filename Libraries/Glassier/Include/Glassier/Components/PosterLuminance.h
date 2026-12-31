#pragma once

#include <Glassier/Types.h>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

// A wallpaper's luminance as iOS measures a poster's for its clock: the median of a luma histogram of the picture under the time.
namespace Glassier::Components {

// What a poster's title style takes when nothing was measured (PRPosterTitleStyleConfiguration's defaultContentsLuminance).
inline constexpr double DefaultContentsLuminance = 0.5;
// The most pixels the area under the clock is measured at (NUPixelCountScalePolicy's target).
inline constexpr double LuminancePixelCount = 524288.0;

// A picture's luma, one byte a pixel: its 8-bit sRGB values through Rec. 601's weights in 1024ths, (306 R + 601 G + 117 B) / 1024.
struct LumaPlane {
    int width{}, height{};
    std::vector<std::uint8_t> y;
};
LumaPlane LumaOf(const Image& image);

// The p percentile (between 0 and 1) of a 256-bin histogram over 0...1, linear inside its bin (NUHistogram's percentile:).
double HistogramPercentile(const std::array<std::uint32_t, 256>& bins, double p);

// The median luminance of `region`, in the plane's pixels: the region cut to the plane, brought down to at most 524288 pixels, its
// histogram's 0.5 percentile. None when nothing of the region lies on the plane.
std::optional<double> MedianLuminance(const LumaPlane& plane, const Rect& region);

} // namespace Glassier::Components
