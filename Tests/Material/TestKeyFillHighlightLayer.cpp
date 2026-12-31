// SwiftUI's key/fill highlight layer to CASDFKeyFillHighlightEffect's values (Material/SdfEffect/KeyFillHighlightLayer.h),
// checked by hand against the readings each case cites (26B131): SDFLayer.updateSDFEffects case 7 (SwiftUICore
// 0x190e593d8..0x190e595fc), the ResolvedHDR CGColor cache's closure (0x1910584a4) and Color.Resolved.makeCGColor
// (0x191057ff4), convert_cgcolor (QuartzCore 0x18deebdec, 0x18dd202a4), -[CASDFLayer _copyRenderLayer:] (0x18e072970) and
// colormatched_layer_color (0x18de2fc80). None of these is pure (each makes or reads a CGColor or an ObjC object), so none
// is run by `re judge`.
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/KeyFillHighlight.h>
#include "Material/SdfEffect/KeyFillHighlightLayer.h"

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

using namespace Glassier::Material;
using namespace Glassier::Material::SdfEffect;

namespace {

const float kNoHeadroom = std::bit_cast<float>(0x7FC00000u);

// The encoding makeCGColor applies per component, written out again: |x| <= 0.0031308 is scaled by 12.92, 1 stays 1,
// otherwise powf(|x|, 0x3ED55555) * 1.055 - 0.055 unfused; the sign is x's (x > 0 keeps it).
float Encoded(float x)
{
    const float m = x > 0.0f ? x : -x;
    float e;
    if (m <= 0.0031308f) e = m * 12.92f;
    else if (m == 1.0f) e = 1.0f;
    else {
        volatile float p = std::pow(m, std::bit_cast<float>(0x3ED55555u)) * 1.055f;
        e = p + -0.055f;
    }
    return x > 0.0f ? e : -e;
}

const Recipe::GlassLayer* FindLayer(const Recipe::ResolvedGlass& glass, const char* kind)
{
    for (const Recipe::GlassLayer& layer : glass.Layers)
        if (layer.Kind == kind) return &layer;
    return nullptr;
}

double One(const Recipe::GlassLayer& layer, const char* name)
{
    for (const Recipe::LayerProperty& p : layer.Properties)
        if (p.Name == name) return p.Values.at(0);
    FAIL("no property ", name);
    return 0.0;
}

}  // namespace

// The cache's closure: a NaN headroom is Color.Resolved.makeCGColor, the components encoded to extended sRGB, the
// opacity as it is, CGColorCreate (headroom 0.0).
TEST_CASE("a ResolvedHDR without headroom is an extended sRGB CGColor of its encoded components")
{
    const CGColorValue white = ResolvedHDRCGColor({1.0f, 1.0f, 1.0f, 0.25f, kNoHeadroom});
    CHECK(white.components[0] == 1.0);
    CHECK(white.components[1] == 1.0);
    CHECK(white.components[2] == 1.0);
    CHECK(white.components[3] == 0.25);
    CHECK(white.headroom == 0.0f);

    const CGColorValue mixed = ResolvedHDRCGColor({0.5f, 0.002f, -0.25f, 1.0f, kNoHeadroom});
    CHECK(mixed.components[0] == double(Encoded(0.5f)));
    CHECK(mixed.components[1] == double(0.002f * 12.92f));
    CHECK(mixed.components[2] == double(Encoded(-0.25f)));
    CHECK(mixed.components[2] < 0.0);
}

// A headroom that is a number goes to CGColorCreateWithContentHeadroom, whose stored headroom was not read.
TEST_CASE("a ResolvedHDR with headroom is a seam")
{
    CHECK_THROWS_AS(ResolvedHDRCGColor({1.0f, 1.0f, 1.0f, 1.0f, 2.0f}), std::logic_error);
}

// convert_cgcolor: components premultiplied by the alpha, the headroom CGColorGetContentHeadroom's; an alpha <= 0 is zero.
TEST_CASE("convert_cgcolor premultiplies, and zeroes a colour with no alpha")
{
    const RenderColor c = ConvertCGColor({{1.0, 0.5, 0.25, 0.5}, 0.0f});
    CHECK(c.rgba[0] == 0.5f);
    CHECK(c.rgba[1] == 0.25f);
    CHECK(c.rgba[2] == 0.125f);
    CHECK(c.rgba[3] == 0.5f);
    CHECK(c.headroom == 0.0f);
    const RenderColor none = ConvertCGColor({{1.0, 1.0, 1.0, 0.0}, 0.0f});
    CHECK(none.rgba == std::array<float, 4>{0.0f, 0.0f, 0.0f, 0.0f});
    // Components outside sRGB's range are not converted into the context's space (seam).
    CHECK_THROWS_AS(ConvertCGColor({{1.5, 1.0, 1.0, 1.0}, 0.0f}), std::logic_error);
}

// colormatched_layer_color: the colour back unchanged when it is zero or 0x3C00 x 4, or when the layer's space is the
// context's and the headroom is at most 1; otherwise device_color_from_premul_color (seam).
TEST_CASE("colormatched_layer_color keeps a colour of headroom at most 1")
{
    const std::array<std::uint16_t, 4> c{0x3800, 0x3400, 0x3000, 0x3800};
    CHECK(ColorMatchedLayerColor(c, 0.0f) == c);
    CHECK(ColorMatchedLayerColor(c, 1.0f) == c);
    CHECK_THROWS_AS(ColorMatchedLayerColor(c, 2.0f), std::logic_error);
    CHECK_THROWS_AS(ColorMatchedLayerColor(c, kNoHeadroom), std::logic_error);
    const std::array<std::uint16_t, 4> ones{0x3C00, 0x3C00, 0x3C00, 0x3C00};
    CHECK(ColorMatchedLayerColor(ones, 2.0f) == ones);
    CHECK(ColorMatchedLayerColor({0, 0, 0, 0}, 2.0f) == std::array<std::uint16_t, 4>{0, 0, 0, 0});
}

// updateSDFEffects case 7: the CASDFLayer's effectOffset is the inset; the effect's curvature, global (the layer's
// appliesDisplayAngle), key and fill colours (through the CGColor cache), heights, angles, spreads, amounts and the three
// diffuse scales; the height and spread scales and offsets keep the effect's defaults.
TEST_CASE("updateSDFEffects case 7 sets the effect from the layer's values")
{
    GlassKeyFillHighlight h;
    h.inset = -1.5;
    h.appliesDisplayAngle = false;
    h.curvature = 0.75;
    h.keyColor = {1.0f, 1.0f, 1.0f, 0.5f, kNoHeadroom};
    h.keyAngle = 0.25;
    h.keyHeight = 12.0;
    h.keySpread = 2.0;
    h.keyAmount = 0.3;
    h.fillColor = {1.0f, 1.0f, 1.0f, 0.25f, kNoHeadroom};
    h.fillAngle = 3.0;
    h.fillHeight = 8.0;
    h.fillSpread = 1.5;
    h.fillAmount = 0.4;
    h.diffuseHeightScale = 0.6;
    h.diffuseSpreadScale = 0.7;
    h.diffuseAmountScale = 0.8;
    const KeyFillHighlightEffect e = UpdateKeyFillHighlight(h);
    CHECK(e.effectOffset == -1.5);
    CHECK(e.values.curvature == 0.75);
    CHECK_FALSE(e.values.global);
    REQUIRE(e.values.keyColor.has_value());
    CHECK(e.values.keyColor->rgba == std::array<float, 4>{0.5f, 0.5f, 0.5f, 0.5f});
    CHECK(e.values.keyColor->headroom == 0.0f);
    REQUIRE(e.values.fillColor.has_value());
    CHECK(e.values.fillColor->rgba == std::array<float, 4>{0.25f, 0.25f, 0.25f, 0.25f});
    CHECK(e.values.keyAngle == 0.25);
    CHECK(e.values.keyHeight == 12.0);
    CHECK(e.values.keySpread == 2.0);
    CHECK(e.values.keyAmount == 0.3);
    CHECK(e.values.fillAngle == 3.0);
    CHECK(e.values.fillHeight == 8.0);
    CHECK(e.values.fillSpread == 1.5);
    CHECK(e.values.fillAmount == 0.4);
    CHECK(e.values.diffuseHeightScale == 0.6);
    CHECK(e.values.diffuseSpreadScale == 0.7);
    CHECK(e.values.diffuseAmountScale == 0.8);
    const KeyFillHighlightValues defaults;
    CHECK(e.values.keyHeightScale == defaults.keyHeightScale);
    CHECK(e.values.keyHeightOffset == defaults.keyHeightOffset);
    CHECK(e.values.fillSpreadScale == defaults.fillSpreadScale);
    CHECK(e.values.fillSpreadOffset == defaults.fillSpreadOffset);

    h.appliesDisplayAngle = true;
    CHECK(UpdateKeyFillHighlight(h).values.global);
}

// -[CASDFLayer _copyRenderLayer:]: the render layer's +164 is effectOffset narrowed to float.
TEST_CASE("the render layer's effect offset is the effectOffset as a float")
{
    CHECK(RenderEffectOffset(-1.5) == -1.5f);
    CHECK(RenderEffectOffset(0.1) == 0.1f);
}

// The regular capsule's highlight layer, end to end on the CPU: its values to the effect, configureLayer, SDFNode::apply
// and the uniform encoding. The field flag stays the caller's (its bit 44 is unread).
TEST_CASE("the regular capsule's key/fill highlight reaches the uber draw's arguments")
{
    Recipe::GlassConfiguration configuration;
    configuration.Width = 120.0;
    configuration.Height = 44.0;
    const Recipe::ResolvedGlass glass = Recipe::ResolveGlass(configuration);
    const Recipe::GlassLayer* layer = FindLayer(glass, "SDFLayer.glassKeyFillHighlight");
    REQUIRE(layer != nullptr);
    const GlassKeyFillHighlight h = GlassKeyFillHighlightOf(*layer);
    CHECK(h.inset == One(*layer, "inset"));
    CHECK(h.keyHeight == One(*layer, "keyHeight"));
    CHECK(h.fillAngle == One(*layer, "fillAngle"));
    CHECK(h.diffuseAmountScale == One(*layer, "diffuseAmountScale"));
    CHECK(std::isnan(h.keyColor.headroom));

    const KeyFillHighlightEffect e = UpdateKeyFillHighlight(h);
    const float keyOpacity = float(layer->Properties.at(3).Values.at(3));
    REQUIRE(e.values.keyColor.has_value());
    CHECK(e.values.keyColor->rgba[0] == (keyOpacity > 0.0f ? keyOpacity : 0.0f));
    CHECK(e.values.keyColor->rgba[3] == (keyOpacity > 0.0f ? keyOpacity : 0.0f));
    CHECK_FALSE(e.values.global);

    KeyFillHighlightContext context;
    context.effectOffset = RenderEffectOffset(e.effectOffset);
    context.colorMatch = ColorMatchedLayerColor;
    const auto draws = KeyFillHighlightDraws(ConfigureLayer(e.values), context);
    REQUIRE_FALSE(draws.empty());
    // The capsule's fill angle is the key's plus pi (the composer's `opposite`): with a diffuse lobe, SDFNode::apply's
    // opposite-lobe branch makes the one draw of 68; without one, the one draw of 67.
    const bool diffuse = h.diffuseHeightScale * h.keyHeight != 0.0 || h.diffuseHeightScale * h.fillHeight != 0.0;
    CHECK(draws.size() == 1);
    CHECK(draws[0].textureFunction == (diffuse ? 68 : 67));
    for (const EffectDraw& d : draws) {
        CHECK((d.textureFunction == 67 || d.textureFunction == 68));
        CHECK(d.arguments[11] == context.effectOffset);   // the offset (g0) is argument 11 of both functions
    }
    // The key lobe's limit: keyHeightScale 1 times the key height plus offset 0.
    CHECK(draws[0].arguments[0] == float(h.keyHeight));
}
