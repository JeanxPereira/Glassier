#pragma once

#include <Glassier/Material/GlassDrawContext.h>
#include <Glassier/Material/HighlightGroup.h>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

// The CPU side of the tint group's draws (Notes\QuartzCore\TintGroup26B131.md): the gradient through texture function 61
// (sdf_gradient, its colour map from ColorMap.h as image 1) and the backdrop-aware vibrant colour matrix as blend 42
// (backdrop_aware_vibrant_color_matrix_sover). The kernels are Material/Kernels/UberSdfGradient.glsl.
namespace Glassier::Material::Tint {

// The fragment function SDFNode::apply's effect 3 stores in the draw state's +16, the blend prepare_compositing_filter
// gives a backdrop-aware vibrant colour matrix (v16 = 2752512, byte 2 = 42), and the destIn blend of the tint group's
// mask (blend_function_info[8], 0x18e10603c: `00 00 04`, the colour Zero, Source alpha: out = dest * source.a).
inline constexpr std::uint8_t kSdfGradientTextureFunction = 61;
inline constexpr std::uint8_t kBackdropAwareVibrantBlend = 42;
inline constexpr std::uint8_t kDestInBlend = 8;

// SDFNode::apply effect 3 (the CASDFGradientEffect): Context+176 the render layer's effect offset (+164), +180 the first
// location (0 without locations), +184 the last (1 without), +188 -1 / (last - first) in float; +256..+268 the node's colour
// halves (its tail +80) widened (FCVTL). Arguments 0..3 and 20..23 of the sixty encode_uniform_function_args reads; the
// rest are left as the context holds them (zero here).
std::array<float, 60> SdfGradientArguments(float effectOffset, const std::optional<std::vector<float>>& locations,
                                           const std::array<std::uint16_t, 4>& colorHalves);

// encode_uniform_function_args for texture function 61: texture_function_info[61] (0x18e105dcc, `00 0c 8c 00 00 00 00 00`)
// lists a float4 (descriptor 0x0c) from +176, written as floats at `destination` aligned up to 16 where the float there
// compares unequal (a NaN always), then a half4 (0x8c) from +256, FCVT'ed and written at the next 8 where the half there
// compares unequal; `changed` set by any write; `destination` ends past the half4. Its flags byte (+3) is 0: no colour from
// *(context +16) +24.
void EncodeSdfGradientFunctionArgs(const std::array<float, 60>& arguments, std::uint8_t*& destination, bool& changed);

// prepare_compositing_filter for a filter of type 61 (vibrancy_strength_reduction's backdrop-aware vibrant colour matrix,
// a4 false): the record of type 780 (PrepareCompositingVibrantColorMatrix), the blend byte 42.
SdfEffect::CompositingVibrantColorMatrix PrepareCompositingBackdropAwareVibrantColorMatrix(
    const SdfEffect::VibrantColorMatrixFilter& filter, float gain, float gamma);

// SDFNode::apply's effect 2 (the CASDFFillEffect of the tint group's destIn mask, 0x18dfc19f8 ~597-612) draws texture
// function 60 (sdf_fill): Context+176 the render layer's effect offset (+164), +180 and +184..+188 zero, +256 the effect's
// colour (+24..+36) times the node's colour halves (its tail +80, FCVTL) when they are not all 1. Arguments 0..3 and 20..23
// of the sixty encode_uniform_function_args reads (texture_function_info[60], 0x18e105dc4, `00 8c 8c 00 00 00 00 00`: two
// half4s; flags 0, so a destIn blend goes to the pipeline). Over an inlined element it draws emit_sdf_bounds(context,
// element, 0, 1, 4096, 1, 0, ...), over a field surface bind_filter_surface and the field's quads, as effect 3 does.
inline constexpr std::uint8_t kSdfFillTextureFunction = 60;
// The contour gradient's (CASDFGradientContourEffect, SDFNode::apply's effect 4, 0x18dfc26b8): UberSdfContour.glsl.
inline constexpr std::uint8_t kSdfContourTextureFunction = 62;
std::array<float, 60> SdfFillArguments(float effectOffset, const std::array<float, 4>& color,
                                       const std::array<std::uint16_t, 4>& nodeColorHalves);

// ImagingNode::render (0x18dd89c58 ~306-318) before a node whose gstate's blend byte (+80) is 42: into a surface with no
// parent (Context+744's +8 null: the window's own target) and no detached layer (the display's has_detached_layers) the
// node's blend and the draw state's +496 become 43, the destination read as the backdrop; with a parent it stays 42.
std::uint8_t ImplicitBackdropBlend(std::uint8_t blend, bool surfaceHasParent, bool detachedLayers);

// With blend 42 and get(27) (~320-445): the node's bounds (+144) grown by one pixel each way (left as they are when a side
// passes 1073741822; when the smaller side is below 1 not grown; a grown side below 1 empties them), the clip bounds
// (get_clip_bounds) met with the current surface's (Context+744, +56) and then with the grown node; an empty clip or
// meeting is empty. create_surface(1, those bounds, kImplicitBackdropSurfaceFlags, "implicit-backdrop-vibrant-color-matrix")
// makes the memoryless surface (+101 bit 3; MetalContext::add_memoryless_textures 0x18df61254: an RGBA16Float (115)
// texture of the target's size, usage 5, storage memoryless, attachment 1 of the target's pass), pushed with a3 false and
// a4 8, filled by capture_in_place_backdrop(renderer, true, ...), popped; the node applied; the surface released. Without
// +101 bit 3 the fault "Unable to render backdrop-aware vibrant color matrix filter while existing memoryless offscreen
// surface in use" is logged and the node applied with no backdrop.
inline constexpr std::uint32_t kImplicitBackdropSurfaceFlags = 0x80F;
Filter::Bounds ImplicitBackdropBounds(const Filter::Bounds& node, const Filter::Bounds& clip, const Filter::Bounds& surface);

}  // namespace Glassier::Material::Tint
