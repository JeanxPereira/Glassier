#pragma once

// SwiftUI's key/fill highlight layer (`Material.Layer.SDFLayer.Contents.GlassKeyFillHighlight`, the recipe's
// `SDFLayer.glassKeyFillHighlight`) to the CASDFLayer and CASDFKeyFillHighlightEffect that draw it, as 26B131 does it:
//
//   SwiftUI.SDFLayer.updateSDFEffects case 7 (SwiftUICore 0x190e58b7c, the case at 0x190e593d8..0x190e595fc): the layer's
//   inset is the CASDFLayer's effectOffset, appliesDisplayAngle the effect's `global`, the two colours go through
//   Color.ResolvedHDR's CGColor cache, every other value is set as it is; the height and spread scales and offsets are not
//   set (the effect's defaults stay).
//   -> the colours into the context's space (CA::Render::convert_cgcolor, in configureLayer)
//   -> the render layer's effect offset (-[CASDFLayer _copyRenderLayer:], a float at +164)
//   -> the colour matching SDFNode::apply asks for (CA::OGL::colormatched_layer_color).
//
// Glassier draws into one colour space, sRGB (the window's): the context's space and every layer's. That is Glassier's
// premise, not a reading; where Apple's path would convert between two spaces these functions throw instead.

#include <Glassier/Material/KeyFillHighlight.h>

#include <array>
#include <cstdint>

namespace Glassier::Material::Recipe {
struct GlassLayer;
}

namespace Glassier::Material::SdfEffect {

// Color.ResolvedHDR: the linear extended-sRGB components, the opacity, and the headroom (NaN: none).
struct ResolvedHDR {
    float red = 0.0f, green = 0.0f, blue = 0.0f, opacity = 0.0f;
    float headroom = 0.0f;
};

// A CGColor in the extended sRGB space SwiftUI makes its colours in: the four components (CGFloat) and the content headroom
// CGColorGetContentHeadroom reads.
struct CGColorValue {
    std::array<double, 4> components{};
    float headroom = 0.0f;
};

// The cache's closure (`static Color.ResolvedHDR.cache`, 0x1910584a4): with no headroom, Color.Resolved.makeCGColor
// (0x191057ff4), each component encoded to sRGB in float (|x| <= 0.0031308: 12.92 |x|; 1 stays 1; else powf(|x|, 5/12)
// 1.055 - 0.055, unfused) with the sign of x, the opacity as it is, CGColorCreate (headroom 0.0). A headroom that is a
// number goes to CGColorCreateWithContentHeadroom, whose stored headroom was not read: throws std::logic_error.
CGColorValue ResolvedHDRCGColor(const ResolvedHDR& color);

// CA::Render::convert_cgcolor (0x18deebdec, convert_cgcolor_to_float 0x18dd202a4) into the context's space: an alpha <= 0
// is zero; otherwise the components narrowed to float and the RGB multiplied by the alpha; the headroom is the CGColor's.
// The components in the context's space are the colour's own (sRGB, Glassier's premise) only inside 0..1: a component
// outside is a conversion this does not make (throws std::logic_error).
RenderColor ConvertCGColor(const CGColorValue& color);

// The layer's values as updateSDFEffects case 7 reads them from the enum payload (offsets from the box's +0x10).
struct GlassKeyFillHighlight {
    double inset = 0.0;                // +0x10, the CASDFLayer's effectOffset
    bool appliesDisplayAngle = false;  // +0x18, the effect's global
    double curvature = 0.0;            // +0x20
    ResolvedHDR keyColor;              // +0x28
    double keyAngle = 0.0, keyHeight = 0.0, keySpread = 0.0, keyAmount = 0.0;      // +0x40 .. +0x58
    ResolvedHDR fillColor;                                                         // +0x60
    double fillAngle = 0.0, fillHeight = 0.0, fillSpread = 0.0, fillAmount = 0.0;  // +0x78 .. +0x90
    double diffuseHeightScale = 0.0, diffuseSpreadScale = 0.0, diffuseAmountScale = 0.0;  // +0x98 .. +0xA8
};

// The recipe's layer (Recipe::ResolveGlass) as the values above, by its property names. Throws std::invalid_argument for
// another kind of layer or a missing property.
GlassKeyFillHighlight GlassKeyFillHighlightOf(const Recipe::GlassLayer& layer);

// The CASDFLayer's effectOffset and its effect's values.
struct KeyFillHighlightEffect {
    KeyFillHighlightValues values;
    double effectOffset = 0.0;
};

// SDFLayer.updateSDFEffects, case 7. Throws where ResolvedHDRCGColor or ConvertCGColor do.
KeyFillHighlightEffect UpdateKeyFillHighlight(const GlassKeyFillHighlight& layer);

// -[CASDFLayer _copyRenderLayer:layerFlags:commitFlags:]: the render layer's +164, effectOffset narrowed to float.
float RenderEffectOffset(double effectOffset);

// CA::OGL::colormatched_layer_color for a layer in the context's space: the colour (four halves) unchanged when it is zero,
// 0x3C00 x 4, or its headroom is at most 1; otherwise Context::device_color_from_premul_color, unread (throws
// std::logic_error; a NaN headroom is not at most 1). The form KeyFillHighlightContext::colorMatch takes.
std::array<std::uint16_t, 4> ColorMatchedLayerColor(std::array<std::uint16_t, 4> halves, float headroom);

}  // namespace Glassier::Material::SdfEffect
