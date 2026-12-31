#pragma once

// Two effects of an SDF layer (QuartzCore 26B131): CASDFShadowEffect (type 5), a Gaussian's integral over the distance to the shape's edge,
// outside it or turned inside, cut by the shape itself when it punches it out; and CASDFGlassHighlightEffect (type 6), one lobe of light on
// the edge, what the key/fill highlight (KeyFillHighlight.h) draws two of. Both take their values as -[... configureLayer:transaction:]
// leaves them in the render layer's record from +0x18, and give the one draw SDFNode::apply makes of them.
//
// Seams, each an exception: a shadow with an offset (the field sampled twice, the updater's SDFOp), a highlight that turns with the display.

#include <Glassier/Material/SdfPadding.h>
#include <Glassier/Material/KeyFillHighlight.h>

#include <array>
#include <cstdint>
#include <optional>

namespace Glassier::Material::SdfEffect {

inline constexpr std::uint8_t kSdfShadowTextureFunction = 63;
inline constexpr std::uint8_t kSdfShadowPunchoutTextureFunction = 64;
inline constexpr std::uint8_t kSdfGlassHighlightTextureFunction = 65;

struct SdfShadowValues {
    double effectOffset = 0.0;
    RenderColor color;   // premultiplied
    double radius = 0.0;
    double offset[2] = {};
    bool punchout = false, invert = false;
};

struct SdfGlassHighlightValues {
    double effectOffset = 0.0;
    RenderColor color;
    double height = 0.0, curvature = 0.0, angle = 0.0, spread = 0.0, amount = 0.0;
    bool global = false;
};

// The render layer's record of each: its effect bytes, type and effect offset; the smoothing is its shape's to set.
Filter::SdfLayer SdfShadowRecord(const SdfShadowValues& values);
Filter::SdfLayer SdfGlassHighlightRecord(const SdfGlassHighlightValues& values);

// SDFNode::apply's draw of each under the node's colour (four halves). The highlight's is none without an amount or a spread.
EffectDraw SdfShadowDraw(const Filter::SdfLayer& record, const std::array<std::uint16_t, 4>& modulation);
std::optional<EffectDraw> SdfGlassHighlightDraw(const Filter::SdfLayer& record, const std::array<std::uint16_t, 4>& modulation);

}  // namespace Glassier::Material::SdfEffect
