#pragma once

// An SDF group of several elements: what SwiftUI's GlassEffectContainer gives QuartzCore and how QuartzCore draws the
// group's field (Glassier-Evidence Notes/QuartzCore/SdfElementGroup26B131.md). Each element (an SDFElementLayer, layer bit
// 39) is drawn by LayerNode::apply into the field of its SDF layer with texture function 1 over its analytic field; the
// first copies, the next ones blend with sdf_union (blend 58), whose width is the group's smoothness.
#include <Glassier/Material/GlassDrawContext.h>

#include <cstdint>
#include <optional>
#include <span>

namespace Glassier::Material::SdfEffect {

// GlassEffectContainer.init(spacing:content:) (SwiftUICore 0x190c8c0c4) is _GlassEffectContainer.init(smoothness:content:)
// (0x190c89d10): a nil spacing is min(Spacing.defaultValue.width, .height), Spacing.defaultValue (0x1eb718320) being
// (8, 8); a given one is the smoothness as it is. SDFLayer.update(shape:) (0x190e55040) sets it on every CASDFLayer.
double GlassEffectContainerSmoothness(std::optional<double> spacing);

// An element as prepare_sublayers_sdf_blending reads and writes it: its bounds in the target (the render layer's +192),
// its inner padding (Layer+104, which alloc_layer copies from the SDF layer) and Layer+40, whose bit 6 alloc_layer sets.
struct SdfElementLayer {
    Filter::Bounds bounds;
    float inner = 0.0f;
    std::uint32_t flags40 = 0x40;
};

// CA::OGL::LayerNode::prepare_sublayers_sdf_blending over the elements in order (they have no sublayers of their own):
// each element's bounds grown by its inner padding (truncated to an integer) when they are not empty; while the union of
// the elements before it is empty and its grown bounds have area, Layer+40's bits 6 and 7 become 0x80 (the element
// copies); otherwise bit 6 is cleared unless the bounds meet the union. The bounds then join the union.
// CA::shape_union is not read: the union is taken as the region the rectangles cover, met when one of them is met.
void PrepareSublayersSdfBlending(std::span<SdfElementLayer> elements);

// What LayerNode::apply (0x18dd8ab94) does for an element whose contents byte (record +16) is 0: the draw state's blend
// (+496), whether +497 bit 0 stays set, the smoothness splatted at +288 and emit_sdf_bounds_internal's a5 and a6.
struct SdfElementDraw {
    std::uint8_t blend = 0;
    bool blendKept = true;
    float smoothness = 0.0f;
    float a5 = 0.0f;
    float a6 = 0.0f;
};

// The element's Layer+40 (`flags40`), its record's subtraction byte (+17), whether it has an owner (Layer+192), the
// owner's smoothness (its record +156), the owner layer's flags (+32), the element's inner and outer padding (Layer+104,
// +108). Blend 59 with the paddings exchanged for a subtraction; else Layer+40 bit 7 gives blend 1 with +497 cleared, bit 6
// blend 58, neither blend 3. a5 is the outer padding, 4096 when the owner's flags have a bit of 0x180000000400 or there is
// no owner; a6 the other padding clamped to [1, 4096]; the smoothness at least 0.0001 (0 without an owner).
SdfElementDraw SdfElementDrawOf(std::uint32_t flags40, bool subtraction, bool hasOwner, float ownerSmoothness,
                                std::uint64_t ownerFlags, float inner, float outer);

// The owner layer's bit 44 (prepare_sublayers_if_needed, contains_multiple_sdf_elements_helper): set when the SDF layer
// holds two elements or more.
inline constexpr std::uint64_t kSdfMultipleElements = 0x100000000000ull;

// The region of interest of an SDF layer's field (Glassier-Evidence Notes/QuartzCore/FieldRegion26B131.md).
//
// The rasterization bias a Metal context keeps at Context+0x61C: new_metal_context (0x18df51a1c ~879) stores 0x3EFF0000.
inline constexpr float kMetalRasterBias = 0.498046875f;

// CA::OGL::Context::raster_round_rect (0x18de75904): a rectangle whose larger side is 1073741823 or more is the infinite
// bounds (origin -536870911, sides 0x3FFFFFFF); otherwise each edge, narrowed to float, plus the bias (1 - bias for y on a
// destination rotated or flipped), floored.
Filter::Bounds RasterRoundRect(const Filter::Rect& rect, float bias, bool rotatedOrFlipped);

// LayerNode::compute_dod (0x18dd8db14) of an SDF element layer (Layer+32 bits 13 and 39, an owner at Layer+192): the subclass's
// bounds (SDFElementLayer::get_bounds, the render layer's bounds), here already mapped into the target (`bounds`); with a side
// above 0, outset by the owner's transform scale (its column norms `scaleX`, `scaleY`) times the element's Layer+0x68
// (`inner`, alloc_layer's copy of the SDF layer's sdf_padding); rounded out to whole pixels when Layer+41's low nibble is set
// (alloc_layer's 0xFF40, the render layer's allowsEdgeAntialiasing, `edgeAntialiasing`); then raster_round_rect. Empty when
// the bounds have no width.
Filter::Bounds SdfElementDod(const Filter::Rect& bounds, double scaleX, double scaleY, float inner, bool edgeAntialiasing,
                             float bias);

}  // namespace Glassier::Material::SdfEffect
