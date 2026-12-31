#pragma once

// The key/fill highlight of an SDF layer (the recipe's `SDFLayer.glassKeyFillHighlight`) from its effect's values to the
// bytes the uber draw reads, as QuartzCore 26B131 does it:
//
//   CASDFKeyFillHighlightEffect's values (+defaultValues, block 0x18e0757a4)
//   -> the render layer's effect record (-configureLayer:transaction:, 0x18e075b64)
//   -> one or two draws with their float arguments (CA::OGL::SDFNode::apply, effect type 8, 0x18dfc19f8, and
//      emit_sdf_key_fill_highlight_simple, 0x18e00e760)
//   -> the Uniform's union (CA::OGL::MetalContext::encode_uniform_function_args, 0x18df608c4).
//
// Seams, each a parameter or an exception, never a value: the conversion of the effect's CGColors into the context's
// colour space (CA::Render::convert_cgcolor), the gstate's colour halves, the colour matching of the layer colour
// (CA::OGL::colormatched_layer_color), the global light (an effect with `global` set reads the update's light and the
// node's rotation), and the field flag (`drawsField`). KeyFillHighlightLayer.h gives the colours and the colour matching for
// a layer in the context's space, and the effect offset, from SwiftUI's layer.
//
// The field the draw reads (read on 26B131): SwiftUI hangs each CASDFLayer's subset under it (makeSDFEffects), the first
// layer of a shape filter the element layers' own CALayer, each later one an SDFPortalLayer onto it; the regular capsule's
// highlight is a later one (its outputSDF comes first) and its portal copies the subset (prepare_layer0). The element
// group node's cached surface needs two portal copies (SDFState::update_cache_eligible, init_debug's 2.0), so the
// capsule's highlight inlines its one element (LayerNode::try_inline_sdf_element_layer), LayerNode::retain_surface
// returns no surface for effect type 8, and SDFNode::apply draws through emit_sdf_bounds with image function 20, 21 or 22
// (UberSpec.h AnalyticSdfEffectSpec, UberSdfEffect.glsl).

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

namespace Glassier::Material::SdfEffect {

// CA::Render::Color: four floats and the headroom, as convert_cgcolor writes them.
struct RenderColor {
    std::array<float, 4> rgba{};
    float headroom = 0.0f;
};

// The values of a CASDFKeyFillHighlightEffect, defaulted as +defaultValues has them (26B131): white key and fill colours,
// the height and spread scales 1 and offsets 0, heights 20, angles pi/2 and -pi/2, spreads pi, amounts 0.5, the diffuse
// scales 0, curvature 1, not global. The colours are already converted (convert_cgcolor is a seam); a missing key colour
// is zero, a missing fill colour reuses the key colour (configureLayer).
struct KeyFillHighlightValues {
    std::optional<RenderColor> keyColor;
    double keyHeightScale = 1.0, keyHeightOffset = 0.0, keySpreadScale = 1.0, keySpreadOffset = 0.0;
    std::optional<RenderColor> fillColor;
    double fillHeightScale = 1.0, fillHeightOffset = 0.0, fillSpreadScale = 1.0, fillSpreadOffset = 0.0;
    double keyHeight = 20.0, keyAngle = 1.5707963267948966, keySpread = 3.141592653589793, keyAmount = 0.5;
    double fillHeight = 20.0, fillAngle = -1.5707963267948966, fillSpread = 3.141592653589793, fillAmount = 0.5;
    double diffuseHeightScale = 0.0, diffuseAmountScale = 0.0, diffuseSpreadScale = 0.0;
    double curvature = 1.0;
    bool global = false;
};

// The effect record configureLayer writes into the render layer, by its byte offsets: the effect type 8 at +152, the key
// colour +24 and its headroom +40, the key height and spread scales and offsets +44..+56, the fill colour +60 and headroom
// +76, then sixteen floats +80..+140 (fill height scale, offset, spread scale, offset; key height, angle, spread, amount;
// fill height, angle, spread, amount; diffuse height, amount and spread scales; curvature), `global` +144, zeros to +152.
struct KeyFillHighlightRecord {
    std::array<std::uint8_t, 160> bytes{};

    float Float(unsigned offset) const;
};

// -[CASDFKeyFillHighlightEffect configureLayer:transaction:].
KeyFillHighlightRecord ConfigureLayer(const KeyFillHighlightValues& values);

// One draw of the effect: its texture function (67 or 68) and the context's float arguments from +176 (60 floats, +176 ..
// +412: the function's arguments, colour 0 at +256, colour 1 at +336), as encode_uniform_function_args reads them.
struct EffectDraw {
    std::uint8_t textureFunction = 0;
    std::array<float, 60> arguments{};
};

// What SDFNode::apply takes from outside the record: the layer's effect offset (the render layer's +164), the field flag
// (the flag emit_sdf_key_fill_highlight_simple writes at +224: true when the SDF owner's CA::OGL::Layer+0x20 has bit 43
// or 44; bit 44 is set by LayerNode::prepare_sublayers_if_needed when the owner holds two or more SDF elements, bit 43
// when its gaussianRadius is above 0 or a descendant's node carries 0x400000 or 0x10000000), the gstate's four colour
// halves (binary16, 0x3C00 each when the draw is unmodulated), and the colour matching of a colour (its four halves) at a
// headroom, which returns the four halves drawn.
struct KeyFillHighlightContext {
    float effectOffset = 0.0f;
    bool drawsField = true;
    std::array<std::uint16_t, 4> modulation{0x3C00, 0x3C00, 0x3C00, 0x3C00};
    std::function<std::array<std::uint16_t, 4>(std::array<std::uint16_t, 4> halves, float headroom)> colorMatch;
};

// SDFNode::apply for effect type 8: one draw of texture function 67 when the diffuse lobes are empty, one draw of 68 when
// the two lobes point opposite ways, otherwise two draws of 67 (the key and fill lobes, then the diffuse ones). Throws
// std::logic_error for a global effect (the light is a seam) and when `colorMatch` is empty.
std::vector<EffectDraw> KeyFillHighlightDraws(const KeyFillHighlightRecord& record, const KeyFillHighlightContext& context);

// What the draws of the highlights share: 1 / amount - 2 as a float, and a premultiplied colour times the node's halves, narrowed to halves,
// matched at its headroom and back.
float AmountArgument(double amount);
std::array<float, 4> DrawnColour(std::array<float, 4> color, float headroom, const std::array<std::uint16_t, 4>& modulation,
                                 const std::function<std::array<std::uint16_t, 4>(std::array<std::uint16_t, 4>, float)>& colorMatch);

// CA::OGL::MetalContext::encode_uniform_function_args for texture function 67, 68 or 53: each argument array of the
// function's descriptors (67: sixteen halves, then four, then four; 68: twenty, four, four; 53, the vibrant colour
// matrix: twenty, one, one), from +176 + 80 i, written as
// halves at `destination` aligned up to the array's 8 bytes, a half written only when it differs (and `changed` set);
// `destination` ends past the last array. Throws std::logic_error for another texture function.
void EncodeUniformFunctionArgs(const std::array<float, 60>& arguments, std::uint8_t textureFunction,
                               std::uint8_t*& destination, bool& changed);

// CA::OGL::MetalContext::encode_uniform_blend_arg for blend `blend` (the spec dword's bits 8..13): blend_function_info's
// flags (0x18e106024, three bytes an entry) with bit 3 (blends 42 and 43) write the 24 floats the draw state's +280 points
// at (`record`; the gstate's +56, Layer+88 for a compositing vibrant colour matrix) as halves at `destination` aligned up
// to 8 bytes, a half written only when it differs (and `changed` set); flags without bits 1..3 write nothing. Flags with
// bit 1 (44..49, 62) take `state`, the draw state's +288..+319, the other sixteen halves 0; flags 4 (58 and 59, an SDF
// element's sdf_union and sdf_subtraction) take its first float (LayerNode::apply's smoothness), the other 23 halves 0.
// `destination` ends 48 bytes past the aligned start.
void EncodeUniformBlendArg(std::uint8_t blend, const std::array<float, 24>& record, std::uint8_t*& destination, bool& changed,
                           const std::array<float, 8>& state = {});

}  // namespace Glassier::Material::SdfEffect
