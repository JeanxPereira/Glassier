#include <Glassier/Material/SdfPadding.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/HighlightGroup.h>
#include <Glassier/Render/Filter.h>

#include <bit>
#include <cmath>
#include <stdexcept>
#include <string>

namespace Glassier::Material::SdfEffect {

namespace {

//@own: one named property of the recipe's group layer, or null
const std::vector<double>* Find(const Recipe::GlassLayer& layer, const char* name)
{
    for (const Recipe::LayerProperty& property : layer.Properties)
        if (property.Name == name) return &property.Values;
    return nullptr;
}

//@own: a one-number property of the recipe's group layer, or its fallback when the composer did not set it
double One(const Recipe::GlassLayer& layer, const char* name, double fallback)
{
    const std::vector<double>* values = Find(layer, name);
    if (values == nullptr) return fallback;
    if (values->size() != 1) throw std::invalid_argument(std::string("GroupLayerValuesOf: property ") + name + " has the wrong size");
    return values->front();
}

//@own: FCVT, a binary16 colour half to float (exact)
float HalfToFloat(std::uint16_t bits)
{
    const std::uint32_t sign = std::uint32_t(bits & 0x8000u) << 16, e = (bits >> 10) & 0x1Fu, m = bits & 0x3FFu;
    if (e == 0x1F) return std::bit_cast<float>(sign | 0x7F800000u | (m << 13));
    const float magnitude = e ? std::ldexp(float(m | 0x400u), int(e) - 25) : std::ldexp(float(m), -24);
    return sign ? -magnitude : magnitude;
}

}  // namespace

// GlassContainer.Configuration as the body stores it at the content's +0, +8: STRB WZR (function 0), then the smaller of
// Spacing.defaultValue's width and height (the FCSEL on height < width, 0x19087a778..0x19087a794).
//@re D SwiftUICore _$s7SwiftUI24GlassEffectLocalModifier08_3DF70D9H23D7473F4D189A049B764CFEFLLV4body7contentQrAA05_ViewF8_ContentVyADG_tF
SdfShapeSmoothing GlassEffectLocalSmoothing(double width, double height)
{
    return {height < width ? height : width, 0};
}

// The loop over sdfEffects (0x190e56410..0x190e5647c): CMP W8 (the shape's +32), #1; B.EQ to setGaussianRadius:, else
// setSmoothness:, D0 the shape's +24. -[CASDFLayer _copyRenderLayer:] narrows both to the render layer's floats.
//@re D SwiftUICore _$s7SwiftUI8SDFLayerC6update5shape4size2in15backdropGroupIDyAA8SDFShapeV_So6CGSizeVAA11DisplayListVAAE12ViewRendererC11EnvironmentVAA08BackdropiJ0OSgtF
void ApplySdfShapeSmoothing(const SdfShapeSmoothing& smoothing, Filter::SdfLayer& layer)
{
    if (smoothing.function == 1)
        layer.gaussian_radius = float(smoothing.smoothness);
    else
        layer.smoothness = float(smoothing.smoothness);
}

// Bit 38 from visit_subclass(SDFLayer) (`+0x20 |= 0x4000000000`), bit 43 from the subclass's gaussianRadius (+160) above
// 0 (pseudocode 1692-1716) or a descendant's node with 0x600000 or 0x10000000 (prepare_sublayers_if_needed), bit 44 from
// contains_multiple_sdf_elements_helper's count of two or more (0x18dfbc100..0x18dfbc130).
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
std::uint64_t SdfOwnerFlags(float gaussianRadius, int elementCount, bool descendantClipsOrSharesEvent)
{
    std::uint64_t flags = 0x4000000000ull;
    if (gaussianRadius > 0.0f || descendantClipsOrSharesEvent) flags |= 0x80000000000ull;
    if (elementCount >= 2) flags |= 0x100000000000ull;
    return flags;
}

// v161 (pseudocode ~915): owner = OGL Layer(node) +0xC0; true when it is null or its +0x20 masked by 0x184000000000 is not
// 0x4000000000.
//@re D QuartzCore __ZN2CA3OGL7SDFNode5applyEfPPNS0_7SurfaceEPf
bool KeyFillDrawsField(std::optional<std::uint64_t> ownerFlags)
{
    if (!ownerFlags.has_value()) return true;
    return (*ownerFlags & 0x184000000000ull) != 0x4000000000ull;
}

//@own: the recipe's group layer by its property names (the tint group's GroupLayer.tint and GroupLayer.destIn too); options are never set by the composer
GroupLayerValues GroupLayerValuesOf(const Recipe::GlassLayer& layer)
{
    if (layer.Kind != "GroupLayer" && layer.Kind != "GroupLayer.tint" && layer.Kind != "GroupLayer.destIn")
        throw std::invalid_argument("GroupLayerValuesOf: not a GroupLayer");
    GroupLayerValues group;
    group.opacity = float(One(layer, "opacity", group.opacity));
    group.gain = float(One(layer, "gain", group.gain));
    group.maxColorComponent = float(One(layer, "maxColorComponent", group.maxColorComponent));
    if (const std::vector<double>* matrix = Find(layer, "blend.colorMatrix")) {
        if (matrix->size() != 20) throw std::invalid_argument("GroupLayerValuesOf: blend.colorMatrix has the wrong size");
        group.blend = GroupLayerValues::Blend::ColorMatrix;
        for (std::size_t i = 0; i < 20; ++i) group.matrix[i] = float((*matrix)[i]);
    } else if (const std::vector<double>* aware = Find(layer, "blend.backdropAwareColorMatrix")) {
        if (aware->size() != 20) throw std::invalid_argument("GroupLayerValuesOf: blend.backdropAwareColorMatrix has the wrong size");
        group.blend = GroupLayerValues::Blend::BackdropColorMatrix;
        for (std::size_t i = 0; i < 20; ++i) group.matrix[i] = float((*aware)[i]);
    } else if (const std::vector<double>* mode = Find(layer, "blend.mode")) {
        if (mode->size() != 1) throw std::invalid_argument("GroupLayerValuesOf: blend.mode has the wrong size");
        group.blend = GroupLayerValues::Blend::Mode;
        group.mode = mode->front();
    } else {
        throw std::invalid_argument("GroupLayerValuesOf: no blend");
    }
    return group;
}

// The tail every effect case reaches (0x190e5a4c0..0x190e5a794): setOpacity: V14 (opacity), setGain: V13 (gain); the
// blend's top two bits: 0 to _RBBlendModeGetCompositingFilter, 1 and 2 to setCompositingFilter: nil and a GraphicsFilter
// of the matrix (+0x10..+0x5F), maxColorComponent (V15) at +0x50 and the flags at +0x54: 1 for kind 2 (backdropAware),
// | 2 when options bit 4 (preservesHue); the tag store (0x1904dff18) makes it case 15. An effect's own filter list is
// empty, so the filters are that one. makeCAFilter case 15 (0x190b45e34): vibrantColorMatrix (_CAFilterCreate 0x12),
// inputColorMatrix (key 0xB), inputBackdropAware (key 5) on flag bit 0, inputClamp (key 8) unless +0x50 is infinite,
// inputClampPreserveHue (key 9) on flag bit 1.
//@re D SwiftUICore _$s7SwiftUI8SDFLayerC16updateSDFEffects33_05C1F5BE6EE7940FED05100EA822F7B3LL3for2at2in15backdropGroupID5blend7opacity7options4gain17maxColorComponentyAA8SDFStyleO_SizAA11DisplayListVAAE12ViewRendererC11EnvironmentVAA08BackdroprS0OSgAA8MaterialVAAE5LayerVABV0R5LayerV5BlendOSfA4_7OptionsVS2ftF
EffectLayerProperties EffectLayerPropertiesOf(const GroupLayerValues& group)
{
    EffectLayerProperties properties;
    properties.opacity = group.opacity;
    properties.gain = group.gain;
    if (group.blend == GroupLayerValues::Blend::Mode) {
        if (group.mode != 26.0 && group.mode != 27.0)
            throw std::logic_error("EffectLayerPropertiesOf: a blend mode's compositing filter (RBBlendModeGetCompositingFilter) is not read");
        properties.compositingFilter = group.mode == 26.0 ? Render::Filter::kPlusD : Render::Filter::kPlusL;
        return properties;
    }
    VibrantColorMatrixFilter filter;
    filter.matrix = group.matrix;
    filter.backdropAware = group.blend == GroupLayerValues::Blend::BackdropColorMatrix;
    filter.clampPreservesHue = (group.options & 0x10u) != 0;
    if (!(group.maxColorComponent == std::numeric_limits<float>::infinity())) filter.clamp = group.maxColorComponent;
    properties.filters.push_back(filter);
    return properties;
}

// The filter's value of atom 381 (inputColorMatrix): a vector (+12 == 63) of 20 doubles, narrowed four at a time; any
// other value, or none, the identity (1 at 0, 6, 12, 18).
//@re D QuartzCore __ZN2CA3OGL23get_filter_color_matrixEPKNS_6Render6FilterERNS_11ColorMatrixE
std::array<float, 20> FilterColorMatrix(const std::optional<std::array<double, 20>>& inputColorMatrix)
{
    std::array<float, 20> matrix{};
    if (inputColorMatrix.has_value()) {
        for (std::size_t i = 0; i < 20; ++i) matrix[i] = float((*inputColorMatrix)[i]);
    } else {
        matrix[0] = matrix[6] = matrix[12] = matrix[18] = 1.0f;
    }
    return matrix;
}

// The branch without inputBackdropAware: the gstate's colour halves (Context+16 -> +8); not 0x3C00 x 4, each RGB row of
// the matrix times the channel over the alpha (0 unless the alpha is above 0) and the alpha row times the alpha; draw
// state +16 = 53; the twenty floats by columns at +176..+252; +256 = powf(inputClamp (0 unset; dword_1ED92C3B0, __bss,
// when not 0), 1 / Context+616); +336 = inputClampPreserveHue (0 unset; 1 under the debug byte of xmmword_1ED92C6A4 +10,
// __bss); emit_filter_quads_color with the colour.
//@re D QuartzCore __ZN2CA3OGLL27render_vibrant_color_matrixERNS0_8RendererEPKNS_6Render6FilterEPNS0_7SurfaceEfRKNS0_5LayerE
VibrantColorMatrixDraw VibrantColorMatrixDrawOf(const VibrantColorMatrixFilter& filter, std::array<std::uint16_t, 4> modulation,
                                                float gamma)
{
    if (filter.backdropAware)
        throw std::logic_error("VibrantColorMatrixDrawOf: a backdrop-aware vibrant colour matrix (capture_in_place_backdrop, program 52) is not read");
    std::array<float, 20> m = filter.matrix;
    const bool ones = modulation[0] == 0x3C00 && modulation[1] == 0x3C00 && modulation[2] == 0x3C00 && modulation[3] == 0x3C00;
    if (!ones) {
        const float alpha = HalfToFloat(modulation[3]);
        const float inverse = alpha > 0.0f ? 1.0f / alpha : 0.0f;
        const float scale[4] = {inverse * HalfToFloat(modulation[0]), HalfToFloat(modulation[1]) * inverse,
                                HalfToFloat(modulation[2]) * inverse, alpha};
        for (std::size_t row = 0; row < 4; ++row)
            for (std::size_t column = 0; column < 5; ++column) m[row * 5 + column] *= scale[row];
    }
    VibrantColorMatrixDraw draw;
    draw.fragmentProgram = 53;
    for (std::size_t column = 0; column < 5; ++column)
        for (std::size_t row = 0; row < 4; ++row) draw.arguments[column * 4 + row] = m[row * 5 + column];
    draw.arguments[20] = std::pow(filter.clamp.value_or(0.0f), 1.0f / gamma);
    draw.arguments[40] = filter.clampPreservesHue ? 1.0f : 0.0f;
    draw.vertexColor = modulation;
    return draw;
}

// `*(Context+744) == surface`: the draw state's image function byte (+17 + i) = 42, no bind_surface; otherwise
// Context::bind_surface.
//@re D QuartzCore __ZN2CA3OGLL19bind_filter_surfaceERNS0_7ContextEPNS0_7SurfaceEfi
std::uint8_t FilterSourceImageFunction(bool sourceIsCurrentTarget)
{
    // Context::bind_surface (0x18dd5fad0) stores the surface's +153 & 0x3F at ContextState +17 + i; a surface from
    // create_surface_with_properties (0x18df66650) has +152 = (0x10000000 | count & 1 | Bpp << 16) & 0x7FE0FFFE over
    // calloc'ed memory, a recycled one +152 & 0x30FFC0FF (bits 8..13 cleared): image function 0.
    return sourceIsCurrentTarget ? 42 : 0;
}

// array_rect(scale * x, scale * y, scale * (w + x), scale * (h + y)) from the surface's bounds (+56, +60, +64, +68, ints
// converted to float before the multiply); the last four vertices' +16 (s, t): (0, 0), (w, 0), (w, h), (0, h).
//@re D QuartzCore __ZN2CA3OGLL23emit_filter_quads_colorERNS0_7ContextEPNS0_7SurfaceEfNS0_13ExtendedColorE
FilterQuad FilterQuadOf(int x, int y, int width, int height, float scale)
{
    FilterQuad quad;
    quad.x0 = scale * float(x);
    quad.y0 = scale * float(y);
    quad.x1 = scale * float(width + x);
    quad.y1 = scale * float(height + y);
    const float w = float(width), h = float(height);
    quad.texcoords = {0.0f, 0.0f, w, 0.0f, w, h, 0.0f, h};
    return quad;
}

// LABEL_20..LABEL_83 (pseudocode ~453-680): a compositing filter of type 780 with inputBackdropAware makes filter 0x30B
// (v421); any other enabled compositing filter but 567 ends the reduction (LABEL_82). Then LABEL_31 unless the
// LayerNode's +104 equals +96; one filter (v22 == 1) else LABEL_31; the filter's +13 bit 0 else LABEL_82; type 779 and
// get(30) else LABEL_82; without inputBackdropAware type 780 (vibrant_color_matrix_name), the filter's inputs copied;
// prepare_compositing_filter unless v12 (ext +376 == Context+704); Layer+32 |= 0x8000. Bit 0x8000 makes v252 null
// (~1920): no prepare_filters.
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
VibrancyReduction VibrancyStrengthReduction(const VibrancyReductionInputs& layer, const VibrantColorMatrixFilter& filter)
{
    VibrancyReduction result;
    if (layer.compositingFilterIsBackdropAwareVibrant)
        throw std::logic_error("VibrancyStrengthReduction: a backdrop-aware compositing vibrant colour matrix (filter 0x30B) is not ported");
    if (layer.compositingFilterType.has_value() && *layer.compositingFilterType != 567u) return result;
    if (!layer.sublayersAtMostOne || layer.filterCount != 1) return result;
    if (!layer.filterEnabled || !layer.contextReducesVibrancy) return result;
    std::uint32_t type = 780u;
    if (filter.backdropAware) {
        // ~616-648: get(27) else LABEL_82; the render layer (+16) +128 set, LABEL_82; prepare_layers over the LayerNode's
        // sublayers (+96) with a5 the top node's +240 bit 0x800000, the layers it made deallocated; a7 set, LABEL_82; else
        // type 61 (vibrant_color_matrix_name, the filter's inputs).
        if (!layer.contextHasMemorylessTargets || layer.renderLayerWord128Set) return result;
        if (PrepareLayersProbe(layer.sublayerNodeFlags)) return result;
        type = 61u;
    }
    if (!layer.layerIsRenderRoot) result.compositingFilterType = type;
    result.filtersDropped = true;
    return result;
}

//@re D QuartzCore __ZN2CA3OGL14prepare_layersERNS0_8RendererERNS0_5LayerERK13x_link_structRKNS0_6GstateEbRbSB_
bool PrepareLayersProbe(const std::vector<std::uint32_t>& sublayerNodeFlags)
{
    bool a7 = false;
    for (const std::uint32_t flags : sublayerNodeFlags) a7 = a7 || (flags & 0x600000u) != 0 || (flags & 0x10000000u) != 0;
    return a7;
}

// Type 780, a4 false (LABEL_90): get_filter_color_matrix; ext +340 above 1: v30 = powf(gain, 1 / Context+616), the
// float4s 0..2 times v30, float4 3 times (v30, v30, v30, 1); uniform_swizzle_4x4_bias_matrix (0x18e00d9b8, the matrix
// by columns) into a malloc'ed 0x60; [20] = powf(inputClamp (0 unset; dword_1ED92C3B0 when not 0), 1 / Context+616),
// [21] = (float)inputClampPreserveHue (1 under BYTE10(xmmword_1ED92C6A4)), the eleventh qword 0; Layer+88 = the record;
// Layer+40 | 0x20, its byte 2 = 0x2B (v16 = 2818048); LABEL_167: +42 != 3 adds 0x100000 to Layer+32. The filter's +24
// (calloc'ed) is 0, so the 0x700000 branch is not taken.
//@re D QuartzCore __ZN2CA3OGL26prepare_compositing_filterERNS0_8RendererERNS0_5LayerEPKNS_6Render6FilterEb
CompositingVibrantColorMatrix PrepareCompositingVibrantColorMatrix(const VibrantColorMatrixFilter& filter, float gain, float gamma)
{
    std::array<float, 20> m = filter.matrix;
    if (gain > 1.0f) {
        const float s = std::pow(gain, 1.0f / gamma);
        for (std::size_t i = 0; i < 15; ++i) m[i] *= s;
    }
    CompositingVibrantColorMatrix c;
    for (std::size_t column = 0; column < 5; ++column)
        for (std::size_t row = 0; row < 4; ++row) c.record[4 * column + row] = m[5 * row + column];
    c.record[20] = std::pow(filter.clamp.value_or(0.0f), 1.0f / gamma);
    c.record[21] = filter.clampPreservesHue ? 1.0f : 0.0f;
    c.blend = 0x2B;
    c.layerBlendWordBits = 0x20u;
    c.layerFlags = 0x100000u;
    return c;
}

}  // namespace Glassier::Material::SdfEffect
