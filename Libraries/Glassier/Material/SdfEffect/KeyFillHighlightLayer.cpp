#include <Glassier/Material/GlassRecipe.h>
#include "Material/SdfEffect/KeyFillHighlightLayer.h"

#include <bit>
#include <cmath>
#include <stdexcept>
#include <string>

namespace Glassier::Material::SdfEffect {

namespace {

// One component as makeCGColor and the cache's closure encode it (0x19105801c..0x1910580a4): FCSEL |x| on x > 0, B.LS
// against 0x3B4D2E1C (0.0031308) to the FMUL by 0x414EB852 (12.92), B.EQ 1.0 keeps 1, else powf(|x|, 0x3ED55555), FMUL
// 0x3F870A3D (1.055), FADD 0xBD6147AE (-0.055); FCSEL the sign on x > 0.
//@re D SwiftUICore _$s7SwiftUI5ColorV8ResolvedVAAE11makeCGColor33_A45C110C8134A7DB30776EFC6CE1E8A6LLSo0F3RefayF
float EncodeComponent(float x)
{
    const float magnitude = x > 0.0f ? x : -x;
    float encoded;
    if (magnitude <= std::bit_cast<float>(0x3B4D2E1Cu)) {
        encoded = magnitude * std::bit_cast<float>(0x414EB852u);
    } else if (magnitude == 1.0f) {
        encoded = 1.0f;
    } else {
        const float scaled = std::pow(magnitude, std::bit_cast<float>(0x3ED55555u)) * std::bit_cast<float>(0x3F870A3Du);
        encoded = scaled + std::bit_cast<float>(0xBD6147AEu);
    }
    return x > 0.0f ? encoded : -encoded;
}

//@own: one named property of the recipe's layer, its values
const std::vector<double>& Values(const Recipe::GlassLayer& layer, const char* name, std::size_t count)
{
    for (const Recipe::LayerProperty& property : layer.Properties)
        if (property.Name == name) {
            if (property.Values.size() != count)
                throw std::invalid_argument(std::string("GlassKeyFillHighlightOf: property ") + name + " has the wrong size");
            return property.Values;
        }
    throw std::invalid_argument(std::string("GlassKeyFillHighlightOf: no property ") + name);
}

//@own: a ResolvedHDR property of the recipe's layer (red, green, blue, opacity, headroom)
ResolvedHDR Color(const Recipe::GlassLayer& layer, const char* name)
{
    const std::vector<double>& v = Values(layer, name, 5);
    return {float(v[0]), float(v[1]), float(v[2]), float(v[3]), float(v[4])};
}

}  // namespace

// The closure (0x1910584a4): FCMP the headroom with itself, NaN to makeCGColor (0x1910586dc); else
// CGColorCreateWithContentHeadroom (0x191058688). makeCGColor stores the encoded components and the opacity as CGFloats and
// calls CGColorCreate, which is CGColorCreateWithContentHeadroomAndComponents(space, components, 0.0) (CoreGraphics
// 0x181edd92c); CGColorGetContentHeadroom (0x1822c7b6c) reads that 0.0 back for a space that is not image-specific.
//@re D SwiftUICore _$s7SwiftUI5ColorVAAE11ResolvedHDRV5cache33_A45C110C8134A7DB30776EFC6CE1E8A6LLAA11ObjectCacheCyAESo10CGColorRefaGvpZfiAkEYbcfU_
CGColorValue ResolvedHDRCGColor(const ResolvedHDR& color)
{
    if (!std::isnan(color.headroom))
        throw std::logic_error("ResolvedHDR.cache: CGColorCreateWithContentHeadroom's stored headroom is not read (seam)");
    CGColorValue out;
    out.components = {double(EncodeComponent(color.red)), double(EncodeComponent(color.green)),
                      double(EncodeComponent(color.blue)), double(color.opacity)};
    out.headroom = 0.0f;
    return out;
}

// convert_cgcolor_to_float: CGColorGetAlpha <= 0 stores zeros; CA_CGColorGetRGBComponents into the context's space, the
// four narrowed to float (FCVTN), RGB times the alpha (FMUL by lane). convert_cgcolor then stores the headroom,
// CGColorGetContentHeadroom for a CGColor.
//@re D QuartzCore __ZN2CA6Render15convert_cgcolorEP7CGColorP12CGColorSpaceRNS0_5ColorEPPNS0_7PatternE
RenderColor ConvertCGColor(const CGColorValue& color)
{
    RenderColor out;
    out.headroom = color.headroom;
    if (color.components[3] <= 0.0) return out;
    for (unsigned i = 0; i < 3; ++i)
        if (!(color.components[i] >= 0.0 && color.components[i] <= 1.0))
            throw std::logic_error("convert_cgcolor: an extended-range component into the context's space (seam)");
    const float alpha = float(color.components[3]);
    for (unsigned i = 0; i < 3; ++i) out.rgba[i] = float(color.components[i]) * alpha;
    out.rgba[3] = alpha;
    return out;
}

//@own: reads the recipe layer's properties by the names GlassRecipe's HighlightsLayer gives them
GlassKeyFillHighlight GlassKeyFillHighlightOf(const Recipe::GlassLayer& layer)
{
    if (layer.Kind != "SDFLayer.glassKeyFillHighlight")
        throw std::invalid_argument("GlassKeyFillHighlightOf: not a glassKeyFillHighlight layer: " + layer.Kind);
    const auto one = [&](const char* name) { return Values(layer, name, 1)[0]; };
    GlassKeyFillHighlight h;
    h.inset = one("inset");
    h.appliesDisplayAngle = one("appliesDisplayAngle") != 0.0;
    h.curvature = one("curvature");
    h.keyColor = Color(layer, "keyColor");
    h.keyAngle = one("keyAngle");
    h.keyHeight = one("keyHeight");
    h.keySpread = one("keySpread");
    h.keyAmount = one("keyAmount");
    h.fillColor = Color(layer, "fillColor");
    h.fillAngle = one("fillAngle");
    h.fillHeight = one("fillHeight");
    h.fillSpread = one("fillSpread");
    h.fillAmount = one("fillAmount");
    h.diffuseHeightScale = one("diffuseHeightScale");
    h.diffuseSpreadScale = one("diffuseSpreadScale");
    h.diffuseAmountScale = one("diffuseAmountScale");
    return h;
}

// Case 7 (0x190e593d8..0x190e595fc): LDR D15 +0x10 -> setEffectOffset: on the CASDFLayer; LDRB +0x18 -> setGlobal:;
// D14 +0x20 -> setCurvature:; +0x28 (20 bytes) through the cache -> setKeyColor:; LDP D12, D13 +0x40 -> setKeyAngle:,
// setKeyHeight:; LDP D11, D9 +0x50 -> setKeySpread:, setKeyAmount:; +0x60 -> setFillColor:; LDP D8, D10 +0x78 ->
// setFillAngle:, setFillHeight:; +0x88, +0x90 -> setFillSpread:, setFillAmount:; +0x98, +0xA0, +0xA8 ->
// setDiffuseHeightScale:, setDiffuseSpreadScale:, setDiffuseAmountScale:. The setters store the doubles as they are
// (-[CASDFKeyFillHighlightEffect setKeyHeight:] 0x18e076444); the colours are retained CGColors converted in configureLayer.
//@re D SwiftUICore _$s7SwiftUI8SDFLayerC16updateSDFEffects33_05C1F5BE6EE7940FED05100EA822F7B3LL3for2at2in15backdropGroupID5blend7opacity7options4gain17maxColorComponentyAA8SDFStyleO_SizAA11DisplayListVAAE12ViewRendererC11EnvironmentVAA08BackdroprS0OSgAA8MaterialVAAE5LayerVABV0R5LayerV5BlendOSfA4_7OptionsVS2ftF
KeyFillHighlightEffect UpdateKeyFillHighlight(const GlassKeyFillHighlight& h)
{
    KeyFillHighlightEffect e;
    e.effectOffset = h.inset;
    e.values.curvature = h.curvature;
    e.values.global = h.appliesDisplayAngle;
    e.values.keyColor = ConvertCGColor(ResolvedHDRCGColor(h.keyColor));
    e.values.keyHeight = h.keyHeight;
    e.values.keyAngle = h.keyAngle;
    e.values.keySpread = h.keySpread;
    e.values.keyAmount = h.keyAmount;
    e.values.fillColor = ConvertCGColor(ResolvedHDRCGColor(h.fillColor));
    e.values.fillHeight = h.fillHeight;
    e.values.fillAngle = h.fillAngle;
    e.values.fillSpread = h.fillSpread;
    e.values.fillAmount = h.fillAmount;
    e.values.diffuseHeightScale = h.diffuseHeightScale;
    e.values.diffuseSpreadScale = h.diffuseSpreadScale;
    e.values.diffuseAmountScale = h.diffuseAmountScale;
    return e;
}

// -[CASDFLayer effectOffset] narrowed (FCVT S0, D0) into the subclass's word 41 (+164).
//@re D QuartzCore -[CASDFLayer _copyRenderLayer:layerFlags:commitFlags:]
float RenderEffectOffset(double effectOffset)
{
    return float(effectOffset);
}

// The early returns: the colour 0 or 0x3C003C003C003C00; then, the layer's space being the context's (Glassier's
// premise), `a4 <= 1.0` (false for a NaN); past them Context::device_color_from_premul_color.
//@re D QuartzCore __ZN2CA3OGL24colormatched_layer_colorERNS0_8RendererEPKNS0_5LayerENS0_13ExtendedColorEf
std::array<std::uint16_t, 4> ColorMatchedLayerColor(std::array<std::uint16_t, 4> halves, float headroom)
{
    if (halves == std::array<std::uint16_t, 4>{0, 0, 0, 0}) return halves;
    if (halves == std::array<std::uint16_t, 4>{0x3C00, 0x3C00, 0x3C00, 0x3C00}) return halves;
    if (headroom <= 1.0f) return halves;
    throw std::logic_error("colormatched_layer_color: device_color_from_premul_color for a headroom above 1 (seam)");
}

}  // namespace Glassier::Material::SdfEffect
