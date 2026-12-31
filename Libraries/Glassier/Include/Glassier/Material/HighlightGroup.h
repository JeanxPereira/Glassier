#pragma once

// What the key/fill highlight's draw takes from around it, as 26B131 does it (Glassier-Evidence
// Notes/QuartzCore/KeyFillHighlightLayer26B131.md, "The field flag" and "The highlight group"):
//
// The field flag. SwiftUI's glass shape is an SDFShape whose PathSet carries a smoothness and a smoothness function; the
// function comes from the glass container's configuration, which for a lone glass effect is GlassEffectLocalModifier's:
// the default function (0) and the smaller side of Spacing.defaultValue. SDFLayer.update(shape:) sets the smoothness as
// every CASDFLayer's gaussianRadius when the function is 1 and as its smoothness otherwise; the OGL owner's bit 43 is set
// for a gaussian radius above 0, so the regular capsule's highlight draws without the field.
//
// The group. The recipe's GroupLayer around SDFLayer.glassKeyFillHighlight is not a layer of its own: updateSDFEffects
// recurses into each GroupLayer of an SDFStyle group with the GroupLayer's blend, opacity, options, gain and
// maxColorComponent, and sets them on the effect's CASDFLayer: opacity, gain, and for a colour matrix blend no compositing
// filter and one vibrantColorMatrix filter. On a Metal context (ContextProperty 30) prepare_layer_image reduces that lone
// filter to a compositing filter of type 780 before any FilterNode is made: the layer's blend becomes 43 (the uber
// shader's vibrant_color_matrix_sover, which reads the destination) with the matrix record at Layer+88, the filters are
// dropped, and the SDFNode, which never needs a surface, draws into the current target with that blend. The FilterNode
// functions below (render_vibrant_color_matrix, texture function 53) are the path of a context without property 30.
//
// Seams (unread, each an exception, never a value): a GroupLayer blend mode (RBBlendModeGetCompositingFilter), a
// backdrop-aware vibrant colour matrix (capture_in_place_backdrop and program 52); what is NOT read and so not here: the
// node arrangement that runs the filter over the highlight's SDFNode (prepare_filters, filter_node, in place or through an
// intermediate, and the blend the highlight is drawn into it with), fragment program 53's kernel, emit_filter_quads_color.

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

namespace Glassier::Material::Filter {
struct SdfLayer;
}

namespace Glassier::Material::Recipe {
struct GlassLayer;
}

namespace Glassier::Material::SdfEffect {

// static Spacing.defaultValue (SwiftUICore 0x1eb718320, __DATA): (8, 8). No writer in SwiftUICore (its setter and modify
// have no callers there).
inline constexpr double kSpacingDefaultValue[2] = {8.0, 8.0};

// The PathSet's smoothing (SDFShape +24, +32): the smoothness and the function (_ShapeSet.SmoothnessFunction; 0 the
// default, 1 gaussianRadius).
struct SdfShapeSmoothing {
    double smoothness = 0.0;
    std::uint8_t function = 0;
};

// GlassEffectLocalModifier.body: the container's configuration, function 0 and min(width, height) of the spacing.
SdfShapeSmoothing GlassEffectLocalSmoothing(double width = kSpacingDefaultValue[0], double height = kSpacingDefaultValue[1]);

// SDFLayer.update(shape:): setGaussianRadius: when the function is 1, setSmoothness: otherwise, narrowed to the render
// layer's floats (+0xA0, +0x9C).
void ApplySdfShapeSmoothing(const SdfShapeSmoothing& smoothing, Filter::SdfLayer& layer);

// The SDF owner's CA::OGL::Layer +0x20 bits the field flag reads: bit 38 (visit_subclass(SDFLayer)), bit 43 when the
// layer's gaussianRadius is above 0 (prepare_layer_image) or a descendant's node carries 0x400000 or 0x10000000
// (prepare_sublayers_if_needed: masksToBounds with rounded corners, a shared-event surface), bit 44 for two or more SDF
// elements (prepare_sublayers_if_needed).
std::uint64_t SdfOwnerFlags(float gaussianRadius, int elementCount, bool descendantClipsOrSharesEvent);

// SDFNode::apply's field flag: true without an owner or when (owner +0x20) & 0x184000000000 is not 0x4000000000.
bool KeyFillDrawsField(std::optional<std::uint64_t> ownerFlags);

// Material.Layer.SDFLayer.GroupLayer (56 bytes): the blend (+8; its payload's two bits: 0 a blend mode, 1 a colour
// matrix, 2 a colour matrix applied backdrop-aware), opacity (+16), options (+40), gain (+44), maxColorComponent (+48).
// GroupLayer.init(_:blend:opacity:) gives options 0, gain 1 and maxColorComponent infinity.
struct GroupLayerValues {
    enum class Blend : std::uint8_t { Mode, ColorMatrix, BackdropColorMatrix };
    Blend blend = Blend::Mode;
    double mode = 0.0;
    std::array<float, 20> matrix{};
    float opacity = 1.0f;
    std::uint32_t options = 0;
    float gain = 1.0f;
    float maxColorComponent = std::numeric_limits<float>::infinity();
};

// The recipe's GroupLayer by its property names (opacity, gain, blend.mode or blend.colorMatrix, maxColorComponent).
// Throws std::invalid_argument for another kind of layer or a missing blend.
GroupLayerValues GroupLayerValuesOf(const Recipe::GlassLayer& layer);

// GraphicsFilter case 15 as makeCAFilter makes it: a vibrantColorMatrix CAFilter with inputColorMatrix, inputBackdropAware
// (flag bit 0), inputClamp (unless infinite) and inputClampPreserveHue (flag bit 1).
struct VibrantColorMatrixFilter {
    std::array<float, 20> matrix{};
    std::optional<float> clamp;
    bool clampPreservesHue = false;
    bool backdropAware = false;
};

// What updateSDFEffects sets on the effect's CASDFLayer from its group: opacity, gain, the compositing filter (a CAFilter's type, 0 for a
// colour matrix blend, which has none) and the filters (an effect has none of its own).
struct EffectLayerProperties {
    float opacity = 1.0f;
    float gain = 1.0f;
    std::uint16_t compositingFilter = 0;
    std::vector<VibrantColorMatrixFilter> filters;
};

// A blend mode's compositing filter is RBBlendModeGetCompositingFilter's: 26 plusD, 27 plusL. Throws std::logic_error for another.
EffectLayerProperties EffectLayerPropertiesOf(const GroupLayerValues& group);

// CA::OGL::get_filter_color_matrix: inputColorMatrix's twenty doubles narrowed to float, the identity without one.
std::array<float, 20> FilterColorMatrix(const std::optional<std::array<double, 20>>& inputColorMatrix);

// CA::OGL::Context::Context's +0x268 (0x400E147B), the power render_vibrant_color_matrix takes the clamp's root of.
inline constexpr float kContextGamma = std::bit_cast<float>(0x400E147Bu);

// render_vibrant_color_matrix without backdrop awareness: fragment program 53 (draw state +16), sixty floats from
// Context+176 (the matrix by columns at +176..+252, the clamp at +256, preserve-hue at +336, the rest 0 here), and the
// quads' colour (emit_filter_quads_color's), the gstate's colour halves.
struct VibrantColorMatrixDraw {
    std::uint8_t fragmentProgram = 0;
    std::array<float, 60> arguments{};
    std::array<std::uint16_t, 4> vertexColor{};
};

// Throws std::logic_error for a backdrop-aware filter (the backdrop capture and program 52 are not read).
VibrantColorMatrixDraw VibrantColorMatrixDrawOf(const VibrantColorMatrixFilter& filter, std::array<std::uint16_t, 4> modulation,
                                                float gamma);

// bind_filter_surface: the image function a filter's source surface takes: 42 (the destination) when it is the context's
// current target, otherwise Context::bind_surface's, the surface's own (+153 & 0x3F), which is 0 for every surface
// create_surface_with_properties makes.
std::uint8_t FilterSourceImageFunction(bool sourceIsCurrentTarget);

// emit_filter_quads_color's quad for one clip rectangle: the source surface's bounds times the scale, and the four
// vertices' texture coordinates (s, t) in array_rect's order: (0, 0), (w, 0), (w, h), (0, h).
struct FilterQuad {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    std::array<float, 8> texcoords{};
};
FilterQuad FilterQuadOf(int x, int y, int width, int height, float scale);

// CA::OGL::MetalContext::get's answer to ContextProperty 30 (0x18dd45d64: the cases returning 1), which lets
// prepare_layer_image reduce a lone vibrant colour matrix filter to a compositing filter.
inline constexpr bool kMetalContextReducesVibrancy = true;

// CA::OGL::MetalContext::get's answer to ContextProperty 27 (0x18dd45d64: memoryless targets, Context+1585 bit 0 clear),
// which lets prepare_layer_image reduce a backdrop-aware vibrant colour matrix to compositing filter 61.
inline constexpr bool kMetalContextHasMemorylessTargets = true;

// prepare_layers' a7 (0x18de35018: 0x18de35090..0x18de350ac): set by any prepared sublayer whose top node's +240 has
// 0x200000 or 0x400000 (TST W9, #0x600000) or 0x10000000 (UBFX W10, W9, #0x1C, #1).
bool PrepareLayersProbe(const std::vector<std::uint32_t>& sublayerNodeFlags);

// What prepare_layer_image's vibrancy strength reduction (vibrancy_strength_reduction, inlined) looks at on the layer.
struct VibrancyReductionInputs {
    // The render layer's compositing filter (ext +88) when it is enabled (+13 bit 0), by type.
    std::optional<std::uint32_t> compositingFilterType;
    // A compositing filter of type 780 with inputBackdropAware (the branch that makes a filter of type 0x30B).
    bool compositingFilterIsBackdropAwareVibrant = false;
    // The number of the render layer's filters (ext +96).
    std::size_t filterCount = 0;
    // The LayerNode's sublayer links (+96, +104) are equal: no sublayer or one.
    bool sublayersAtMostOne = true;
    // The one filter's +12 bit 8 (CAFilter's enabled; -[CAFilter CA_copyRenderValue] shifts its +0x18 by 8).
    bool filterEnabled = true;
    // Context::get(30).
    bool contextReducesVibrancy = kMetalContextReducesVibrancy;
    // The render layer's ext +376 equals Context+704 (Renderer::render's separated or tracked layer).
    bool layerIsRenderRoot = false;
    // For a backdrop-aware filter: Context::get(27); whether the render layer's +128 is set (unnamed: set, the filter
    // stays); the +240 words of the top nodes of the sublayers prepare_layers prepares (the probe).
    bool contextHasMemorylessTargets = kMetalContextHasMemorylessTargets;
    bool renderLayerWord128Set = false;
    std::vector<std::uint32_t> sublayerNodeFlags;
};

struct VibrancyReduction {
    // Layer+32 |= 0x8000: prepare_filters is not run, so the layer has no FilterNode.
    bool filtersDropped = false;
    // The compositing filter prepare_compositing_filter is given: 780 (vibrant_color_matrix_name) with the filter's inputs,
    // or 61 for a backdrop-aware one (backdropAwareVibrantColorMatrixSourceOver).
    std::optional<std::uint32_t> compositingFilterType;
};

// The reduction for a layer whose one filter is `filter` (vibrantColorMatrix, 779). A backdrop-aware filter is reduced to
// type 61 when get(27) holds, the render layer's +128 is null and the probe of its sublayers finds nothing; else it stays.
// Throws std::logic_error for a backdrop-aware compositing vibrant colour matrix (filter 0x30B).
VibrancyReduction VibrancyStrengthReduction(const VibrancyReductionInputs& layer, const VibrantColorMatrixFilter& filter);

// prepare_compositing_filter for the reduced filter (type 780, a4 false): the layer's blend byte (+42), the 0x60-byte
// record at Layer+88 (the matrix by columns, the clamp's root, preserve-hue, two zeros), the bits added to Layer+40 and
// to Layer+32.
struct CompositingVibrantColorMatrix {
    std::uint8_t blend = 0;
    std::array<float, 24> record{};
    std::uint32_t layerBlendWordBits = 0;
    std::uint64_t layerFlags = 0;
};

// `gain` the render layer's ext +340 (1 when the layer has no ext), `gamma` Context+616.
CompositingVibrantColorMatrix PrepareCompositingVibrantColorMatrix(const VibrantColorMatrixFilter& filter, float gain, float gamma);

}  // namespace Glassier::Material::SdfEffect
