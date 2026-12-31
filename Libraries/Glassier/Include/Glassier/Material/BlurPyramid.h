#pragma once

#include <Glassier/Material/GlassDrawContext.h>
#include <Glassier/Material/KeyValueArray.h>
#include <Glassier/Material/Transform.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>

namespace Glassier::Material {

// An integer rectangle: origin, then size (QuartzCore's CA::Bounds).
struct Bounds {
    std::int32_t x = 0, y = 0, w = 0, h = 0;
};

// What CA::OGL::compute_variable_blur_parameters decides about a backdrop's blur pyramid, at the offsets of the record it
// writes. The record carries no field names; these are by role.
struct VariableBlurParameters {
    float minRadiusScaled = 0.0f;    // +0x00: the smallest blur radius times 1.6
    float maxRadiusScaled = 0.0f;    // +0x04: the largest blur radius times 1.6
    std::uint32_t firstLevel = 0;    // +0x08: the first level the blur reads
    std::uint32_t levelCount = 0;    // +0x0C: the pyramid's levels
    float stableScale = 1.0f;        // +0x10: 2 to the power of the stable level: the grid the rectangle is aligned to
    Bounds bounds;                   // +0x14: the aligned rectangle, rounded half away from zero
    double rect[4] {};               // +0x28: the same rectangle before rounding (origin x, y, size x, y)
};
static_assert(offsetof(VariableBlurParameters, firstLevel) == 0x08);
static_assert(offsetof(VariableBlurParameters, bounds) == 0x14);
static_assert(offsetof(VariableBlurParameters, rect) == 0x28);
static_assert(sizeof(VariableBlurParameters) == 0x48);

// `width` x `height` is the backdrop surface, `bounds` the region drawn from it, `minRadius` and `maxRadius` the extremes of
// the glass filters' blur radii in the surface's pixels, `scale` the capture's scale, `hasBlurFill` whether a filter has a
// blur fill (one level fewer), `outset` whether the region grows by 2.8 times the largest radius on each side.
VariableBlurParameters ComputeVariableBlurParameters(std::uint32_t width, std::uint32_t height, const Bounds& bounds,
                                                     float minRadius, float maxRadius, float scale, bool hasBlurFill,
                                                     bool outset);

// What a backdrop group's glass filters ask of its pyramid (Glassier-Evidence Notes/QuartzCore/GlassDrawSeams.md, "The blur
// radius range"): CA::Render::BackdropGroup +0x344 (the least radius), +0x348 (the largest) and +0x350 (has_blur_fill), as
// Updater::prepare_layer starts them (0x18ded36c0..d4).
struct BackdropGroupBlur {
    float minRadius = std::numeric_limits<float>::max();
    float maxRadius = 0.0f;
    bool hasBlurFill = false;
};

// Updater::prepare_layer's accumulation for one glassBackground filter (type 295 on 26B131, keyed here by name): the filter's
// range is r * min(opacities) .. r * max(opacities) (r inputBlurRadius, 30; the opacities inputBlurOpacity0..3, 1, 0.1, 0.1,
// 0.4), widened by the shadow blur radius when the shadow vibrancy is above 0, by the bleed blur radius when inputBleedOpacity
// (1) is, and by the fill radius when a blur fill opacity is; the group keeps the least and the largest, and ORs has_fill.
void AccumulateGlassBackgroundBlur(BackdropGroupBlur& group, const Filter::KeyValueArray& keys);

// prepare_blur_mipmap's call of compute_variable_blur_parameters for the capture `source` (its extent and bounds): the group's
// radii times the capture scale (buffer +0x18) and the largest scale of the current transform, `captureScale` as the scale,
// has_blur_fill, outset true (`MOV W5, #1` at 0x18e079018). None when the source is empty or the group's largest radius is 0.
std::optional<VariableBlurParameters> PrepareBlurMipmap(const BackdropGroupBlur& group, const Filter::Surface& source,
                                                        const Filter::Transform& transform, float captureScale);

// The source's scale the filters read after the pyramid (buffer +0x1C, render's a7[0]): `sourceScale` halved when the pyramid
// skipped its base level (0x18e079094..a8).
float PrepareBlurMipmapSourceScale(float sourceScale, bool baseSkipped);

} // namespace Glassier::Material
