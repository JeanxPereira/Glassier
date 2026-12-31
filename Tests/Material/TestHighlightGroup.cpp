// The key/fill highlight's field flag and its group, from SwiftUI's values to what QuartzCore reads
// (Material/SdfEffect/HighlightGroup.h), checked by hand against the readings each case cites (26B131):
// GlassEffectLocalModifier.body (SwiftUICore 0x19087a754) and static Spacing.defaultValue (0x1eb718320),
// SDFLayer.update(shape:) (0x190e55040), the owner's flags (QuartzCore prepare_layer_image 0x18dd8572c,
// LayerNode::prepare_sublayers_if_needed 0x18dfbbed0) and SDFNode::apply's field flag (0x18dfc19f8);
// SDFLayer.updateSDFEffects (0x190e5a4c0..0x190e5a794), GroupLayer.init (0x19122e294), GraphicsFilter.makeCAFilter case
// 15 (0x190b45e34); get_filter_color_matrix (0x18deb2658), render_vibrant_color_matrix (0x18deb68cc) and
// Context::Context (0x18dd44c68). None is pure enough for `re judge` (each reads an attribute, a CALayer or the context).
#include <Glassier/Material/SdfPadding.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/HighlightGroup.h>

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

using namespace Glassier::Material;
using namespace Glassier::Material::SdfEffect;

namespace {

const Recipe::GlassLayer* FindLayer(const Recipe::ResolvedGlass& glass, const char* kind)
{
    for (const Recipe::GlassLayer& layer : glass.Layers)
        if (layer.Kind == kind) return &layer;
    return nullptr;
}

}  // namespace

// GlassEffectLocalModifier.body: the implicit container's configuration is the default function (0) and the smaller side
// of Spacing.defaultValue, (8, 8) in the image's data.
TEST_CASE("a lone glass effect's container smooths by the default spacing with the default function")
{
    CHECK(kSpacingDefaultValue[0] == 8.0);
    CHECK(kSpacingDefaultValue[1] == 8.0);
    const SdfShapeSmoothing s = GlassEffectLocalSmoothing();
    CHECK(s.smoothness == 8.0);
    CHECK(s.function == 0);
    CHECK(GlassEffectLocalSmoothing(6.0, 9.0).smoothness == 6.0);
}

// SDFLayer.update(shape:): function 1 sets gaussianRadius, any other setSmoothness; the other stays as it was.
TEST_CASE("update(shape:) sets the gaussian radius only for function 1")
{
    Filter::SdfLayer layer;
    ApplySdfShapeSmoothing({8.0, 0}, layer);
    CHECK(layer.smoothness == 8.0f);
    CHECK(layer.gaussian_radius == 0.0f);
    Filter::SdfLayer gaussian;
    ApplySdfShapeSmoothing({3.0, 1}, gaussian);
    CHECK(gaussian.gaussian_radius == 3.0f);
    CHECK(gaussian.smoothness == 0.0f);
}

// The owner's +0x20: bit 38 the SDF mark, bit 43 a gaussian radius above 0 (or a descendant's clip or shared-event mark),
// bit 44 two or more elements. The field flag is true without an owner or when bit 43 or 44 is set.
TEST_CASE("the field flag follows the SDF owner's bits 43 and 44")
{
    CHECK(SdfOwnerFlags(0.0f, 1, false) == 0x4000000000ull);
    CHECK(SdfOwnerFlags(0.5f, 1, false) == (0x4000000000ull | 0x80000000000ull));
    CHECK(SdfOwnerFlags(0.0f, 2, false) == (0x4000000000ull | 0x100000000000ull));
    CHECK(SdfOwnerFlags(0.0f, 1, true) == (0x4000000000ull | 0x80000000000ull));
    CHECK(KeyFillDrawsField(std::nullopt));
    CHECK_FALSE(KeyFillDrawsField(0x4000000000ull));
    CHECK(KeyFillDrawsField(0x4000000000ull | 0x80000000000ull));
    CHECK(KeyFillDrawsField(0x4000000000ull | 0x100000000000ull));
    CHECK(KeyFillDrawsField(0ull));
}

// The regular capsule: one element, smoothness 8 by the default function, no gaussian radius, so the highlight draws
// without the field.
TEST_CASE("the regular capsule's highlight does not draw the field")
{
    Filter::SdfLayer highlight;
    ApplySdfShapeSmoothing(GlassEffectLocalSmoothing(), highlight);
    const std::uint64_t owner = SdfOwnerFlags(highlight.gaussian_radius, 1, false);
    CHECK_FALSE(KeyFillDrawsField(owner));
}

// updateSDFEffects: the effect's CASDFLayer takes the group's opacity and gain; a colour matrix blend clears the compositing
// filter and adds one vibrantColorMatrix filter with the matrix, inputClamp the max colour component (not set when it is
// infinite) and inputClampPreserveHue when options bit 4 is set; the third blend adds inputBackdropAware.
TEST_CASE("a colour matrix group is a vibrantColorMatrix filter on the effect's layer")
{
    GroupLayerValues g;
    g.blend = GroupLayerValues::Blend::ColorMatrix;
    for (int i = 0; i < 20; ++i) g.matrix[std::size_t(i)] = float(i) * 0.25f;
    g.opacity = 0.5f;
    g.gain = 1.5f;
    g.maxColorComponent = 2.0f;
    const EffectLayerProperties p = EffectLayerPropertiesOf(g);
    CHECK(p.opacity == 0.5f);
    CHECK(p.gain == 1.5f);
    CHECK_FALSE(p.compositingFilter);
    REQUIRE(p.filters.size() == 1);
    const VibrantColorMatrixFilter& f = p.filters[0];
    CHECK(f.matrix == g.matrix);
    REQUIRE(f.clamp.has_value());
    CHECK(*f.clamp == 2.0f);
    CHECK_FALSE(f.clampPreservesHue);
    CHECK_FALSE(f.backdropAware);

    g.maxColorComponent = std::numeric_limits<float>::infinity();
    g.options = 0x10;
    const EffectLayerProperties q = EffectLayerPropertiesOf(g);
    CHECK_FALSE(q.filters[0].clamp.has_value());
    CHECK(q.filters[0].clampPreservesHue);

    g.blend = GroupLayerValues::Blend::BackdropColorMatrix;
    CHECK(EffectLayerPropertiesOf(g).filters[0].backdropAware);

    g.blend = GroupLayerValues::Blend::Mode;
    CHECK_THROWS_AS(EffectLayerPropertiesOf(g), std::logic_error);
}

// The recipe's highlight group: opacity 1, gain 1, the key YCC's matrix, maxColorComponent 1.
TEST_CASE("the regular capsule's highlight group is a vibrantColorMatrix clamped at 1")
{
    Recipe::GlassConfiguration configuration;
    configuration.Width = 120.0;
    configuration.Height = 44.0;
    const Recipe::ResolvedGlass glass = Recipe::ResolveGlass(configuration);
    const Recipe::GlassLayer* group = FindLayer(glass, "GroupLayer");
    REQUIRE(group != nullptr);
    const Recipe::GlassLayer* highlightGroup = nullptr;
    for (const Recipe::GlassLayer& layer : glass.Layers)
        if (layer.Kind == "GroupLayer" && layer.Detail == "the key-fill highlight") highlightGroup = &layer;
    REQUIRE(highlightGroup != nullptr);
    const GroupLayerValues g = GroupLayerValuesOf(*highlightGroup);
    CHECK(g.blend == GroupLayerValues::Blend::ColorMatrix);
    CHECK(g.options == 0u);
    const EffectLayerProperties p = EffectLayerPropertiesOf(g);
    CHECK(p.opacity == 1.0f);
    CHECK(p.gain == 1.0f);
    REQUIRE(p.filters.size() == 1);
    REQUIRE(p.filters[0].clamp.has_value());
    CHECK(*p.filters[0].clamp == 1.0f);
}

// get_filter_color_matrix: the inputColorMatrix (twenty doubles narrowed to float), identity without one.
TEST_CASE("the filter's colour matrix, identity without one")
{
    const std::array<float, 20> identity = FilterColorMatrix(std::nullopt);
    for (int i = 0; i < 20; ++i) CHECK(identity[std::size_t(i)] == ((i == 0 || i == 6 || i == 12 || i == 18) ? 1.0f : 0.0f));
    std::array<double, 20> m{};
    m[3] = 0.1;
    CHECK(FilterColorMatrix(m)[3] == float(0.1));
}

// render_vibrant_color_matrix, not backdrop-aware: program 53, the matrix by columns at Context+176 (each RGB row times
// the modulation's channel over its alpha, the alpha row times the alpha, when the modulation is not 0x3C00 x 4), the
// clamp powf(inputClamp, 1 / 2.22) at +256, inputClampPreserveHue at +336, the quads coloured by the modulation.
TEST_CASE("render_vibrant_color_matrix's uniforms")
{
    CHECK(kContextGamma == std::bit_cast<float>(0x400E147Bu));
    VibrantColorMatrixFilter f;
    for (int i = 0; i < 20; ++i) f.matrix[std::size_t(i)] = float(i + 1);
    f.clamp = 1.0f;
    const std::array<std::uint16_t, 4> ones{0x3C00, 0x3C00, 0x3C00, 0x3C00};
    const VibrantColorMatrixDraw d = VibrantColorMatrixDrawOf(f, ones, kContextGamma);
    CHECK(d.fragmentProgram == 53);
    for (int column = 0; column < 5; ++column)
        for (int row = 0; row < 4; ++row)
            CHECK(d.arguments[std::size_t(column * 4 + row)] == f.matrix[std::size_t(row * 5 + column)]);
    CHECK(d.arguments[20] == std::pow(1.0f, 1.0f / kContextGamma));
    CHECK(d.arguments[40] == 0.0f);
    CHECK(d.vertexColor == ones);

    // Unset inputs: inputClamp 0 (powf(0, ...) is 0), preserve hue 0.
    VibrantColorMatrixFilter none;
    none.clampPreservesHue = true;
    const VibrantColorMatrixDraw n = VibrantColorMatrixDrawOf(none, ones, kContextGamma);
    CHECK(n.arguments[20] == 0.0f);
    CHECK(n.arguments[40] == 1.0f);

    // A modulation (r, g, b, a) = (0.5, 0.25, 0.25, 0.5): RGB rows times c / a, the alpha row times a.
    const std::array<std::uint16_t, 4> m{0x3800, 0x3400, 0x3400, 0x3800};  // 0.5, 0.25, 0.25, 0.5
    const VibrantColorMatrixDraw s = VibrantColorMatrixDrawOf(f, m, kContextGamma);
    const float scale[4] = {1.0f, 0.5f, 0.5f, 0.5f};
    for (int column = 0; column < 5; ++column)
        for (int row = 0; row < 4; ++row)
            CHECK(s.arguments[std::size_t(column * 4 + row)] == f.matrix[std::size_t(row * 5 + column)] * scale[row]);
    CHECK(s.vertexColor == m);

    VibrantColorMatrixFilter aware = f;
    aware.backdropAware = true;
    CHECK_THROWS_AS(VibrantColorMatrixDrawOf(aware, ones, kContextGamma), std::logic_error);
}

// bind_filter_surface (0x18e00e070): the source surface that is the context's current target (+744) is read as image
// function 42 (the uber function's destination); another goes through Context::bind_surface (0x18dd5fad0), which takes
// the surface's own image function (+153 & 0x3F), 0 for every surface create_surface_with_properties makes (0x18df66650:
// +152 = 0x10000000 | Bpp << 16 | count & 1 over calloc'ed memory, a recycled one masked by 0xB0FFC0FF); emit_filter_quads_color (0x18e00e138): per clip rectangle one quad, the
// source surface's bounds (+56: x, y, w, h) times the scale, texture coordinates (0, 0) .. (w, h) in the order of
// array_rect's four vertices, each with the colour.
TEST_CASE("the filter's source as image 0 and emit_filter_quads_color's quad")
{
    CHECK(FilterSourceImageFunction(true) == 42);
    CHECK(FilterSourceImageFunction(false) == 0);
    const FilterQuad q = FilterQuadOf(3, -2, 40, 18, 2.0f);
    CHECK(q.x0 == 6.0f);
    CHECK(q.y0 == -4.0f);
    CHECK(q.x1 == 86.0f);
    CHECK(q.y1 == 32.0f);
    const std::array<float, 8> texcoords{0.0f, 0.0f, 40.0f, 0.0f, 40.0f, 18.0f, 0.0f, 18.0f};
    CHECK(q.texcoords == texcoords);
}

// prepare_layer_image (0x18dd8572c, pseudocode ~453-680, the inlined vibrancy_strength_reduction): a layer with no
// compositing filter (or one of type 567), at most one sublayer (LayerNode +96 == +104) and exactly one enabled filter
// (+12 bit 8, CAFilter's enabled) of type 779 that is not backdrop-aware, on a context answering ContextProperty 30
// (MetalContext::get, 0x18dd45d64: 1), gets a compositing filter of type 780 (vibrant_color_matrix_name, the filter's
// own inputs) through prepare_compositing_filter, unless the layer is the context's render root (ext +376 equal to
// Context+704); either way Layer+32 |= 0x8000, and prepare_filters is skipped (~1920).
TEST_CASE("the highlight's vibrant colour matrix becomes a compositing filter on Metal")
{
    VibrantColorMatrixFilter filter;
    filter.clamp = 1.0f;
    VibrancyReductionInputs capsule;
    capsule.filterCount = 1;
    const VibrancyReduction reduced = VibrancyStrengthReduction(capsule, filter);
    CHECK(reduced.filtersDropped);
    REQUIRE(reduced.compositingFilterType.has_value());
    CHECK(*reduced.compositingFilterType == 780u);
    CHECK(kMetalContextReducesVibrancy);

    VibrancyReductionInputs root = capsule;
    root.layerIsRenderRoot = true;
    const VibrancyReduction rootReduced = VibrancyStrengthReduction(root, filter);
    CHECK(rootReduced.filtersDropped);
    CHECK_FALSE(rootReduced.compositingFilterType.has_value());

    for (const auto change : {0, 1, 2, 3, 4, 5}) {
        VibrancyReductionInputs other = capsule;
        if (change == 0) other.contextReducesVibrancy = false;
        if (change == 1) other.filterCount = 2;
        if (change == 2) other.filterCount = 0;
        if (change == 3) other.filterEnabled = false;
        if (change == 4) other.sublayersAtMostOne = false;
        if (change == 5) other.compositingFilterType = 600u;
        const VibrancyReduction kept = VibrancyStrengthReduction(other, filter);
        CHECK_FALSE(kept.filtersDropped);
        CHECK_FALSE(kept.compositingFilterType.has_value());
    }
    VibrancyReductionInputs normal = capsule;
    normal.compositingFilterType = 567u;
    CHECK(VibrancyStrengthReduction(normal, filter).filtersDropped);

    VibrancyReductionInputs awareCompositing = capsule;
    awareCompositing.compositingFilterIsBackdropAwareVibrant = true;
    awareCompositing.compositingFilterType = 780u;
    CHECK_THROWS_AS(VibrancyStrengthReduction(awareCompositing, filter), std::logic_error);
}

// The backdrop-aware branch (prepare_layer_image ~616-648): get(27) (memoryless targets), the render layer's +128 null, and
// the prepare_layers probe of the layer's sublayers (each top node's +240 with 0x600000 or 0x10000000 sets a7) false: type
// 61; any of them otherwise keeps the filter.
TEST_CASE("a backdrop-aware vibrant colour matrix becomes compositing filter 61 when the probe finds nothing")
{
    VibrantColorMatrixFilter aware;
    aware.clamp = 1.2f;
    aware.backdropAware = true;
    VibrancyReductionInputs gradient;
    gradient.filterCount = 1;
    gradient.sublayerNodeFlags = {0x0u};
    const VibrancyReduction reduced = VibrancyStrengthReduction(gradient, aware);
    CHECK(reduced.filtersDropped);
    REQUIRE(reduced.compositingFilterType.has_value());
    CHECK(*reduced.compositingFilterType == 61u);
    CHECK(kMetalContextHasMemorylessTargets);

    for (const auto change : {0, 1, 2, 3, 4}) {
        VibrancyReductionInputs other = gradient;
        if (change == 0) other.contextHasMemorylessTargets = false;
        if (change == 1) other.renderLayerWord128Set = true;
        if (change == 2) other.sublayerNodeFlags = {0x0u, 0x200000u};
        if (change == 3) other.sublayerNodeFlags = {0x400000u};
        if (change == 4) other.sublayerNodeFlags = {0x10000000u};
        const VibrancyReduction kept = VibrancyStrengthReduction(other, aware);
        CHECK_FALSE(kept.filtersDropped);
        CHECK_FALSE(kept.compositingFilterType.has_value());
    }
    CHECK_FALSE(PrepareLayersProbe({0x1000000u, 0x800000u, 0x100000u}));
    CHECK(PrepareLayersProbe({0x1u, 0x600000u}));
}

// The tint group's layers in the recipe: a GroupLayer.tint with blend.backdropAwareColorMatrix is a backdrop-aware group.
TEST_CASE("a backdrop-aware colour matrix group is a backdrop-aware vibrantColorMatrix filter")
{
    Recipe::GlassLayer tint;
    tint.Kind = "GroupLayer.tint";
    std::vector<double> matrix(20, 0.0);
    matrix[0] = matrix[6] = matrix[12] = matrix[18] = 1.0;
    tint.Properties = {{"blend.backdropAwareColorMatrix", matrix}, {"opacity", {1.0}}, {"maxColorComponent", {1.2}}};
    const GroupLayerValues values = GroupLayerValuesOf(tint);
    CHECK(values.blend == GroupLayerValues::Blend::BackdropColorMatrix);
    const EffectLayerProperties properties = EffectLayerPropertiesOf(values);
    REQUIRE(properties.filters.size() == 1);
    CHECK(properties.filters[0].backdropAware);
    CHECK(properties.filters[0].clamp == std::optional<float>(1.2f));
    CHECK(properties.filters[0].matrix[6] == 1.0f);
}

// prepare_compositing_filter (0x18deb7314) for type 780 without a4: get_filter_color_matrix of the filter's inputs; a gain
// (render layer ext +340) above 1 scales the R, G and B rows (floats 0..14) by powf(gain, 1 / Context+616); a 0x60-byte
// record at Layer+88: uniform_swizzle_4x4_bias_matrix (0x18e00d9b8: the matrix by columns), [20] powf(inputClamp, 1 /
// Context+616), [21] inputClampPreserveHue, [22..23] 0; Layer+40 |= 0x20 and its blend byte 0x2B (43); a blend other than
// 3 adds 0x100000 to Layer+32. The filter's +24 is 0 (calloc'ed by X::Allocator0), so the 0x700000 branch is not taken
// and Layer+32 bit 22 stays clear.
TEST_CASE("the compositing vibrant colour matrix: blend 43 and its record")
{
    VibrantColorMatrixFilter filter;
    for (std::size_t i = 0; i < 20; ++i) filter.matrix[i] = float(i + 1) / 8.0f;
    filter.clamp = 1.0f;
    const CompositingVibrantColorMatrix c = PrepareCompositingVibrantColorMatrix(filter, 1.0f, kContextGamma);
    CHECK(c.blend == 43);
    CHECK(c.layerFlags == 0x100000u);
    CHECK(c.layerBlendWordBits == 0x20u);
    for (std::size_t column = 0; column < 5; ++column)
        for (std::size_t row = 0; row < 4; ++row) CHECK(c.record[4 * column + row] == filter.matrix[5 * row + column]);
    CHECK(c.record[20] == std::pow(1.0f, 1.0f / kContextGamma));
    CHECK(c.record[21] == 0.0f);
    CHECK(c.record[22] == 0.0f);
    CHECK(c.record[23] == 0.0f);
    CHECK((c.layerFlags & 0x480003u) == 0);

    filter.clamp.reset();
    filter.clampPreservesHue = true;
    const CompositingVibrantColorMatrix g = PrepareCompositingVibrantColorMatrix(filter, 2.0f, kContextGamma);
    const float s = std::pow(2.0f, 1.0f / kContextGamma);
    CHECK(g.record[20] == std::pow(0.0f, 1.0f / kContextGamma));
    CHECK(g.record[21] == 1.0f);
    for (std::size_t column = 0; column < 5; ++column) {
        for (std::size_t row = 0; row < 3; ++row) CHECK(g.record[4 * column + row] == filter.matrix[5 * row + column] * s);
        CHECK(g.record[4 * column + 3] == filter.matrix[15 + column]);
    }
}
