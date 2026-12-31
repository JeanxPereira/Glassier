#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

// The colour map of the tint group's gradient (Notes\QuartzCore\TintGroup26B131.md): the CASDFGradientEffect a SwiftUI
// SDFLayer.gradient becomes is a CA::Render::Gradient, and SDFNode::apply draws it with texture function 61
// (sdf_gradient), whose image 1 is the 256-texel map Gradient::create_color_map makes of it.
namespace Glassier::Material::Tint {

// The flags word of an InterpolatedFunction (+0x0C) that create_color_map reads: the stops' colours are interpolated
// premultiplied (CASDFGradientEffect's premultiplied, constructor flag 0x10), and the map spans the first location to the
// last (constructor flag 32, which CASDFGradientEffect always gives) rather than 0 to 1.
inline constexpr std::uint32_t kGradientPremultiplied = 0x1000;
inline constexpr std::uint32_t kGradientSpansLocations = 0x2000;

// One stop's colour as set_colors stores it: the components CA_CGColorGetRGBComponents gives in the context's space
// (not premultiplied), then CGColorGetContentHeadroom.
struct GradientStop {
    float red = 0.0f, green = 0.0f, blue = 0.0f, alpha = 0.0f, headroom = 0.0f;
};

// A CA::Render::Gradient as create_color_map reads it: the flags word, the stops (+0x10 the count, +0x20 the colours), the
// locations (+0x28, one a stop, absent when the function has none) and the interpolations (+0x30, a timing function's
// control points x1, y1, x2, y2 a segment, absent when it has none).
struct Gradient {
    std::uint32_t flags = 0;
    std::vector<GradientStop> stops;
    std::optional<std::vector<float>> locations;
    std::optional<std::vector<std::array<double, 4>>> interpolations;
};

// The map of a2 true: 256 texels of half4 (format 13), RGBA premultiplied, as binary16 bits, and the largest stop headroom
// it met (at least 1), the Image's +0x40.
struct ColorMap {
    std::array<std::uint16_t, 1024> texels{};
    float headroom = 1.0f;
};

// CA::Render::TimingFunction::evaluate (0x18dd01914): the y of the cubic Bezier from (0, 0) through (x1, y1), (x2, y2) to
// (1, 1) at the parameter solved for `x` by eight Newton steps (a slope under 1e-6 stops them) to `epsilon`, else bisected
// on [0, 1] (x outside it clamps the parameter); every step as the binary fuses it.
double EvaluateTimingFunction(const std::array<double, 4>& controlPoints, double x, double epsilon);

// CA::Render::Gradient::create_color_map (0x18dfa9104) with a2 true: none for fewer than two stops or a step that is not
// finite; else each texel's position x (the texel centre over [0, 1], or over [first, last] location with
// kGradientSpansLocations) finds its segment, t = (x - loc_k) / (loc_k+1 - loc_k) through the segment's timing function
// (epsilon 1e-5), and the stops' colours mixed by t (premultiplied first with kGradientPremultiplied; a texel before the
// first stop, past the last or in an empty segment takes one stop's colour), stored premultiplied as halves. The colour
// space of a map whose headroom passes 1 (an extended space) is the caller's: ColorMapSpace in TintDraw.h.
std::optional<ColorMap> CreateColorMap(const Gradient& gradient);

// -[CASDFGradientEffect configureLayer:transaction:] (0x18e073e78) and the setters it calls, as far as create_color_map
// reads them: the InterpolatedFunction constructor (0x18dfa804c) stores (flags << 8) | 0x13 with flags 32 | 2 with
// distances | 4 with interpolations | 0x10 when premultiplied; set_locations (0x18ddb5cb8) adds 0x200, and 0x100 when the
// locations never decrease; set_interpolations (0x18dfa826c) takes each CAMediaTimingFunction's points (0, 0, 1, 1 for any
// other object and for the segments past the array). set_colors' own bits (0x800, 0x4000) are not modelled: no step of
// the map reads them. Throws std::invalid_argument when the distances or interpolations do not match the stops' count.
Gradient SdfGradientOf(const std::vector<GradientStop>& colors, const std::optional<std::vector<float>>& distances,
                       const std::optional<std::vector<std::array<double, 4>>>& interpolations, bool premultiplied);

}  // namespace Glassier::Material::Tint
