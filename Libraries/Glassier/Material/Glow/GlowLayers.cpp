// The glow's two layers (SwiftUICore's FlexCoreInteractionModifier.GlowContainer, 26B131): their color matrices, the filters' records
// and the little layer's frame. Glassier-Evidence Notes/SwiftUICore/FlexGlow26B131.md.
#include <Glassier/Material/Glow.h>

#include "../Recipe/RecipeInternal.h"

#include <bit>
#include <cmath>
#include <cstring>

namespace Glassier::Material::Glow {
namespace {

using Matrix = Recipe::RecipeColorMatrix;

// `_ColorMatrix.YCC.colorMatrix.getter` (0x190ec51e8): the identity through `apply(blackWhite:saturation:hue:)` (normalized, hue 0)
// and `zapAndQuantize(1e-12, 1e-4)`. Parameters.YCC's matrix (DesignLibrary sub_195ED180C, Recipe::YCCColorMatrix) is the same
// function of black, white and saturation with no fills; the 72-byte YCC has its three nil flags (+28, +48, +68) set.
//@re D SwiftUICore _$s7SwiftUI12_ColorMatrixVAAE3YCCV05colorD0ACvg
Matrix YCCMatrix(float black, float white, float saturation) {
    std::uint8_t ycc[72] = {};
    std::memcpy(ycc + 0, &black, 4);
    std::memcpy(ycc + 4, &white, 4);
    std::memcpy(ycc + 8, &saturation, 4);
    ycc[28] = ycc[48] = ycc[68] = 1;
    return Recipe::YCCColorMatrix(ycc);
}

// The BigGlow layer's YCC (closure #1 in closure #1 of GlowContainer.body, 0x190c1f670): black 0.05 (0x3D4CCCCD), white 1.05
// (0x3F866666), saturation 1.2 (0x3F99999A), hue 0.
//@re D SwiftUICore FlexCoreInteractionModifier.GlowContainer.body.getter
constexpr float kBigBlack = std::bit_cast<float>(0x3D4CCCCDu);

//@re D SwiftUICore FlexCoreInteractionModifier.GlowContainer.body.getter
constexpr float kBigWhite = std::bit_cast<float>(0x3F866666u);

//@re D SwiftUICore FlexCoreInteractionModifier.GlowContainer.body.getter
constexpr float kBigSaturation = std::bit_cast<float>(0x3F99999Au);

// The LittleGlow layer's YCC (closure #2, 0x190c1f904, 0x190c1fb98..0x190c1fbac): black 0, white 1.0, saturation 1.5, hue 0.
//@re D SwiftUICore FlexCoreInteractionModifier.GlowContainer.body.getter
constexpr float kLittleSaturation = 1.5f;

// The linear gray the dodge fill takes: powf(v, 2.4) with v 0.43127963 (0x3EDCD0AF) in the light scheme and 0.7630332
// (0x3F435625) in the dark one (the ColorScheme compared with 1, FCSEL at 0x190c1fa30), exponent 2.4 (0x4019999A).
//@re D SwiftUICore FlexCoreInteractionModifier.GlowContainer.body.getter
constexpr float kGrayLight = std::bit_cast<float>(0x3EDCD0AFu);

//@re D SwiftUICore FlexCoreInteractionModifier.GlowContainer.body.getter
constexpr float kGrayDark = std::bit_cast<float>(0x3F435625u);

//@re D SwiftUICore FlexCoreInteractionModifier.GlowContainer.body.getter
constexpr float kGrayExponent = std::bit_cast<float>(0x4019999Au);

// The shadow's radius is half the frame (FMUL by 0.5 of Layer +0x20, 0x190c1f9c8..0x190c1f9d0).
//@re D SwiftUICore FlexCoreInteractionModifier.GlowContainer.body.getter
constexpr double kShadowRadiusFactor = 0.5;

} // namespace

//@re D SwiftUICore FlexCoreInteractionModifier.GlowContainer.body.getter
Recipe::RecipeColorMatrix GlowBigMatrix() {
    return YCCMatrix(kBigBlack, kBigWhite, kBigSaturation);
}

//@re D SwiftUICore FlexCoreInteractionModifier.GlowContainer.body.getter
float GlowLittleGray(bool dark) {
    return Recipe::LibmPowF(dark ? kGrayDark : kGrayLight, kGrayExponent);
}

// `_ColorMatrix.apply(fills:)` (0x190ec52a4) of one fill (gray, gray, gray, 1) of kind 2 (dodge) on the YCC matrix: the fills'
// matrix from the identity (each channel's encoded value times the fill's opacity, held at 0.99609375, c / (1 - c) + 1 on the
// diagonal), zapAndQuantize(1e-12, 1e-4) (LABEL_126), then the product with the matrix it is applied to. DesignLibrary's
// YCCColorMatrix with no adjustment and one dodge fill is that first part (sub_195F80488, then sub_195F805D0).
//@re D SwiftUICore _$s7SwiftUI12_ColorMatrixVAAE5apply5fillsACSayAcAE4FillOG_tF
Recipe::RecipeColorMatrix GlowLittleMatrix(bool dark) {
    const float gray = GlowLittleGray(dark);
    const float color[4] = {gray, gray, gray, 1.0f};
    std::uint8_t ycc[72] = {};
    const float one = 1.0f;
    std::memcpy(ycc + 4, &one, 4);  // white 1
    std::memcpy(ycc + 8, &one, 4);  // saturation 1
    ycc[28] = 1;                    // no normal fill
    std::memcpy(ycc + 32, color, 16);
    ycc[48] = 0;                    // the dodge fill
    ycc[68] = 1;                    // no burn
    return Recipe::Multiply(Recipe::YCCColorMatrix(ycc), YCCMatrix(0.0f, 1.0f, kLittleSaturation));
}

// The compositing record of a backdrop-aware vibrantColorMatrix with no clamp set: prepare_compositing_filter's (blend 42 for the
// reduced type 61, whose record is type 780's), the layer's gain 1, Context+616 gamma.
//@re D QuartzCore __ZN2CA3OGL26prepare_compositing_filterERNS0_8RendererERNS0_5LayerEPKNS_6Render6FilterEb
std::array<float, 24> GlowRecordOf(const Recipe::RecipeColorMatrix& matrix) {
    SdfEffect::VibrantColorMatrixFilter filter;
    for (int i = 0; i < 20; ++i) filter.matrix[i] = matrix.M[i];
    filter.backdropAware = true;
    return SdfEffect::PrepareCompositingVibrantColorMatrix(filter, 1.0f, SdfEffect::kContextGamma).record;
}

//@re D SwiftUICore FlexCoreInteractionModifier.GlowContainer.body.getter
GlowLayers GlowLayersOf(const GlowValues& values, bool dark) {
    GlowLayers layers;
    layers.big.opacity = values.bigOpacity;
    layers.big.record = GlowRecordOf(GlowBigMatrix());
    layers.little.opacity = values.littleOpacity;
    layers.little.center = {values.x, values.y};
    layers.little.diameter = values.radius;
    layers.little.scale = values.scale;
    layers.little.shadowRadius = values.radius * kShadowRadiusFactor;
    layers.little.record = GlowRecordOf(GlowLittleMatrix(dark));
    return layers;
}

} // namespace Glassier::Material::Glow
