// The clear glass and Control Center's (ClearRecipe.h), 26B131. Judged: Glassier-Evidence\Tools\Glass\ClearRecipeCases.py.
#include "RegularRecipeInternal.h"

#include "Material/Recipe/ClearRecipe.h"

#include <bit>
#include <limits>

namespace Glassier::Material::Recipe {

namespace {

//@own: a Color.Resolved? that is present
void PutColor(std::uint8_t* at, const ResolvedColor& color) {
    Store<ResolvedColor>(at, 0, color);
    at[16] = 0;
}

//@own: a Color.Resolved? that is nil
void PutNoColor(std::uint8_t* at) {
    std::memset(at, 0, 16);
    at[16] = 1;
}

//@own: a run of zero bytes
void Zero(std::uint8_t* s, std::size_t from, std::size_t to) { std::memset(s + from, 0, to - from); }

//@own: a number that is a constant float (its first word, the rest and the kind zero)
void PutConstant(std::uint8_t* at, float value) {
    Store<std::uint64_t>(at, 0, std::bit_cast<std::uint32_t>(value));
    Zero(at, 8, 42);
}

//@own: a smoothstep number over an input: from, to, the two outputs, two nil cells, the kind
void PutStep(std::uint8_t* at, double from, double to, float low, float high) {
    Store<double>(at, 0, from);
    Store<double>(at, 8, to);
    Store<float>(at, 16, low);
    Store<float>(at, 20, high);
    Zero(at, 24, 40);
    at[28] = 1;
    Store<std::uint16_t>(at, 40, 513);
}

//@own: one of the blur's edges: a float and its kind
void PutEdge(std::uint8_t* s, std::size_t at, float value, std::uint8_t kind) {
    Store<float>(s, at, value);
    s[at + 4] = kind;
}

constexpr double kInfinity = std::numeric_limits<double>::infinity();

} // namespace

// The Spec the clear glasses start from, the gated looks (sub_195ED53F0 true). What the binary leaves keeps the Spec's own bytes.
//@re D DesignLibrary DesignLibrary_GlassRecipes_BaseSpec_Schema_method5
void BaseSpec(Spec& spec, const ParametersContext& context, Seams& seams) {
    if (!InactiveDarkSpecularCondition(context)) {
        seams.Hit("BaseSpec: the ungated looks");
        return;
    }
    std::uint8_t* s = spec.Bytes;
    const double pixelLength = Load<double>(context.Bytes, EnvironmentPixelLength);

    // The backdrop scale 0.25 and the shadow.
    Store<std::uint64_t>(s, 0, std::bit_cast<std::uint32_t>(0.25f));
    Store<std::uint64_t>(s, 8, 0);
    Store<double>(s, 16, 0.4);
    Store<double>(s, 24, 0.625);
    Store<double>(s, 32, 40.0);
    PutStep(s + 40, 64.0, 160.0, 0.25f, 0.75f);
    Store<double>(s, 88, 24.0);
    s[145] = 0;
    Store<double>(s, 152, 0.0);
    Store<double>(s, 160, 8.0);
    Store<float>(s, 168, 0.0f);
    Store<float>(s, 172, 1.0f);
    Store<float>(s, 176, 1.2f);
    PutColor(s + 180, ResolvedSRGB(0.0f, 0.0f, 0.0f, 0.1f));
    PutNoColor(s + 200);
    PutNoColor(s + 220);
    Store<double>(s, 240, 64.0);
    Store<double>(s, 248, 160.0);
    Store<double>(s, 256, 0.0);
    Store<double>(s, 264, 1.0);
    Store<std::uint64_t>(s, 272, 0);
    s[280] = 1;
    Store<std::uint64_t>(s, 288, 0);
    Store<std::uint16_t>(s, 296, 513);
    // The blur.
    Store<float>(s, 304, 1.0f);
    Store<float>(s, 308, 1.0f);
    Store<float>(s, 312, 0.5f);
    Store<float>(s, 316, 0.5f);
    Store<float>(s, 320, 1.0f);
    PutEdge(s, 324, 0.5f, 1);
    PutEdge(s, 332, -1.0f, 0);
    PutEdge(s, 340, 0.0f, 0);
    PutEdge(s, 348, 0.0f, 0);
    PutStep(s + 360, 48.0, 120.0, 3.0f, 8.0f);
    Store<std::uint32_t>(s, 404, 0);
    s[408] = 1;
    // The refraction.
    Store<double>(s, 416, 0.25);
    Store<double>(s, 424, 0.0);
    Store<double>(s, 432, 20.0);
    Store<double>(s, 440, -0.8);
    Store<double>(s, 448, -60.0);
    Store<double>(s, 456, kInfinity);
    Store<double>(s, 464, 0.125);
    Store<double>(s, 472, -kInfinity);
    Store<double>(s, 480, kInfinity);
    Store<double>(s, 488, 0.2);
    Store<double>(s, 496, -kInfinity);
    Store<double>(s, 504, kInfinity);
    Store<float>(s, 512, 1.0f);
    // The edge bleed.
    PutStep(s + 520, 64.0, 160.0, 0.0f, 0.5f);
    for (const std::size_t at : {568u, 576u, 584u}) Store<double>(s, at, 0.35);
    Store<double>(s, 592, 120.0);
    Store<float>(s, 600, 0.75f);
    Store<float>(s, 604, 1.0f);
    Store<float>(s, 608, 1.2f);
    for (const std::size_t at : {612u, 632u, 652u}) PutNoColor(s + at);
    s[669] = 1;
    // The face.
    Store<float>(s, 672, 1.0f);
    Store<float>(s, 676, 0.5f);
    Store<float>(s, 680, 1.0f);
    Store<float>(s, 684, 1.0f);
    PutColor(s + 688, ResolvedSRGB(1.0f, 1.0f, 1.0f, 0.4f));
    PutNoColor(s + 708);
    PutNoColor(s + 728);
    Store<float>(s, 748, 1.0f);
    Store<float>(s, 752, 1.0f);
    if (TVCondition(context)) HighlightsDefaultTV(s + SpecHighlights, context.Bytes[EnvironmentColorScheme] == 1);
    else HighlightsDefault(context, s + SpecHighlights, seams);
    // No blur fill, no ring shadow.
    Zero(s, SpecBlurFill, 1180);
    Zero(s, SpecRingShadow, 1212);
    Store<std::uint64_t>(s, 1216, 0);
    // The dark specular follows the pixel.
    const double effectOffset = pixelLength >= 0.5 ? -pixelLength : pixelLength * -1.6;
    const double spread = std::bit_cast<double>(0x3FF4F1A6C638D03Full);
    Store<double>(s, 1224, -effectOffset);
    Store<double>(s, 1232, spread);
    Store<double>(s, 1240, spread);
    Store<double>(s, 1248, 0.4);
    Store<double>(s, 1256, effectOffset);
    Store<double>(s, 1264, pixelLength >= 0.5 ? -0.25 : -0.3);
    // The intelligence.
    Store<float>(s, 1272, 4.0f);
    Store<float>(s, 1276, 0.85f);
    Store<double>(s, 1280, 18.0);
    s[1337] = 0;
    Store<double>(s, 1344, 50.0);
    s[1401] = 0;
    Store<double>(s, 1408, -50.0);
    s[1465] = 0;
    // The background aberration's lensing, and none of the backdrop's.
    Store<double>(s, 1472, 0.2);
    Store<double>(s, 1480, -0.25);
    Store<double>(s, 1488, 0.0);
    Store<std::uint64_t>(s, 1496, 0x3FAAF286BCA1AF28ull);
    Store<std::uint64_t>(s, 1504, 0x3FE1C71C71C71C72ull);
    Store<double>(s, 1512, -0.2);
    Store<double>(s, 1520, 0.0);
    Store<std::uint64_t>(s, 1528, 0xBFD0C152382D7365ull);
    Store<std::uint64_t>(s, 1536, 0x3F800000);
    Zero(s, 1544, 1616);
    // The content lensing: from content effect 2 on.
    Zero(s, SpecContentLensing, SpecContentLensing + 48);
    if (context.Bytes[ContextContentEffect] >= 2) {
        std::uint8_t* lensing = s + SpecContentLensing;
        Store<float>(lensing, 0, 16.0f);
        Store<float>(lensing, 4, -16.0f);
        Store<float>(lensing, 8, -3.3f);
        Store<float>(lensing, 12, 6.6f);
        Store<float>(lensing, 16, -5.0f);
        Store<std::uint64_t>(lensing, 24, 0x3FF921FB54442D18ull);
        Store<float>(lensing, 44, 1.0f);
    }
    // No adaptivity, the SDR adjustment of the gate.
    Zero(s, 1664, 1704);
    Store<std::uint64_t>(s, 1704, 0xFF0000000000ull);
    Zero(s, 1712, 1758);
    Zero(s, SpecSDRAdjustment, 1792);
    Store<float>(s, SpecSDRAdjustment, 1.2f);
    Store<float>(s, SpecSDRAdjustment + 8, 1.0f);
}

// No shadow, no edge bleed, a blur of 0.75 and a face that keeps the backdrop's colour.
//@re D DesignLibrary DesignLibrary_GlassRecipes_ClearSpec_anon_Modifier_Schema_method5
void ClearSpecModifier(Spec& spec, const ParametersContext& context, Seams& seams) {
    if (!InactiveDarkSpecularCondition(context)) {
        seams.Hit("ClearSpec.Modifier: the ungated looks");
        return;
    }
    const std::uint8_t* subvariant = context.Bytes + ContextSubvariant;
    const std::uint16_t named = Load<std::uint16_t>(subvariant, 0);
    if (subvariant[2] == 1 && named >= 53) seams.Hit("ClearSpec.Modifier: the subvariants from 53 on");
    if (subvariant[2] == 1 && (named == 4 || named == 7)) seams.Hit("ClearSpec.Modifier: the subvariants 4 and 7");
    std::uint8_t* s = spec.Bytes;
    Store<std::uint64_t>(s, 0, std::bit_cast<std::uint32_t>(0.5f));
    Store<std::uint64_t>(s, 8, 0);
    Store<double>(s, 416, 0.36);
    Store<std::uint32_t>(s, 512, 0);
    Store<float>(s, 676, 0.125f);
    Store<float>(s, 680, 1.08f);
    Store<float>(s, 684, 1.06f);
    PutColor(s + 688, ResolvedSRGB(1.0f, 1.0f, 1.0f, 0.0f));
    PutNoColor(s + 708);
    PutNoColor(s + 728);
    Zero(s, 40, 82);
    Zero(s, 520, 562);
    Store<std::uint64_t>(s, 240, 0);
    s[297] = 0;
    if (TVCondition(context)) HighlightsDefaultTV(s + SpecHighlights, false);   // the light scheme's, whatever the scheme
    else HighlightsDefault(context, s + SpecHighlights, seams);
    Store<float>(s, 1152, 8.0f);
    Store<float>(s, 1156, 0.65f);
    Store<float>(s, 1160, 0.15f);
    PutConstant(s + 360, 0.75f);
    Store<double>(s, 440, -0.65);
    // The key's and the fill's face.
    for (const std::size_t at : {908u, 980u}) {
        Store<float>(s, at, 0.15f);
        Store<float>(s, at + 4, 1.1f);
        Store<float>(s, at + 8, 1.0f);
        PutNoColor(s + at + 12);
        PutColor(s + at + 32, ResolvedSRGB(0.25f, 0.25f, 0.25f, 1.0f));
        PutNoColor(s + at + 52);
    }
}

// Apple TV's (24K312, sub_1DA469748): no edge bleed, a blur gone from the backdrop's scale, and a face that whitens as the finger comes and presses.
// Judged on the tvOS image: Glassier-Evidence\Tools\Glass\TvRecipeCases.py.
//@re D DesignLibrary sub_1DA469748
void ControlCenterTV(Spec& spec, const ParametersContext& context) {
    std::uint8_t* s = spec.Bytes;
    Store<std::uint64_t>(s, 0, std::bit_cast<std::uint32_t>(0.5f));
    Store<std::uint64_t>(s, 8, 0);
    Zero(s, 520, 562);
    const ResolvedColor none = ResolvedSRGB(1.0f, 1.0f, 1.0f, 0.0f), white = ResolvedSRGB(1.0f, 1.0f, 1.0f, 0.8f);
    const auto face = [&](float first, float second, float third, const ResolvedColor& color) {
        Store<float>(s, 676, first);
        Store<float>(s, 680, second);
        Store<float>(s, 684, third);
        PutColor(s + 688, color);
        PutNoColor(s + 708);
        PutNoColor(s + 728);
    };
    const auto state = static_cast<GlassInteraction>(context.Bytes[ContextInteraction]);
    if (state == GlassInteraction::Rollover) face(0.9f, 1.3f, 1.0f, white);
    else if (state == GlassInteraction::Pressed) face(std::bit_cast<float>(0x3F3D70A3u), std::bit_cast<float>(0x3F9C28F5u), 1.06f, ResolvedColorMix(white, 0.8, none));
    else face(0.1f, 0.9f, 1.3f, none);
}

// The Mac's: sub_195F0AB90, which the idiom 3 has alone, then its own numbers over it.
//@re D DesignLibrary DesignLibrary_GlassRecipes_ControlCenterRecipe_anon_IdiomModifier_Schema_method5
void ControlCenterIdiomModifier(Spec& spec, const ParametersContext& context, Seams& seams) {
    if (TVCondition(context)) return ControlCenterTV(spec, context);
    if (!InactiveDarkSpecularCondition(context) || context.Bytes[EnvironmentIdiom] != 1) {
        seams.Hit("ControlCenterRecipe.IdiomModifier: the ungated looks, the idioms other than the Mac's and Apple TV's");
        return;
    }
    std::uint8_t* s = spec.Bytes;
    // The blur: a radius of 4.
    PutConstant(s + 360, 4.0f);
    Store<float>(s, 308, 1.0f);
    Store<float>(s, 312, 0.1f);
    Store<float>(s, 316, 0.5f);
    Store<float>(s, 320, 1.0f);
    PutEdge(s, 324, -100.0f, 0);
    PutEdge(s, 332, -1.0f, 0);
    PutEdge(s, 340, 0.0f, 0);
    PutEdge(s, 348, 0.0f, 0);
    // The refraction.
    Store<double>(s, 416, 0.225);
    Store<double>(s, 424, 0.0);
    Store<double>(s, 432, 25.0);
    Store<double>(s, 440, -2.0);
    Store<double>(s, 448, -80.0);
    Store<double>(s, 456, kInfinity);
    Store<std::uint64_t>(s, 464, 0x3FA2474538EF34D7ull);
    Store<std::uint64_t>(s, 488, 0x3FB2474538EF34D7ull);
    Store<float>(s, 512, 0.1525f);
    // The face.
    Store<float>(s, 676, 0.125f);
    Store<float>(s, 680, 0.8f);
    Store<float>(s, 684, 1.2f);
    PutColor(s + 688, ResolvedSRGB(0.0f, 0.0f, 0.0f, 0.0f));
    Store<double>(s, 1264, -0.3);
}

// The clear / tinted preference: below a half the blur shrinks, above it a blur fill comes.
//@re D DesignLibrary DesignLibrary_GlassRecipes_ClearDiffusionAmount_Schema_method5
void ClearDiffusionAmount(Spec& spec, const ParametersContext& context, Seams&) {
    if (!InactiveDarkSpecularCondition(context)) return;
    const std::uint8_t* diffusion = context.Bytes + EnvironmentDiffusion;
    if (diffusion[4] == 1) return;
    const float amount = Load<float>(diffusion, 0);
    std::uint8_t* s = spec.Bytes;
    if (amount >= 0.5f) {
        if (amount == 0.5f) return;
        Store<float>(s, 1164, 16.0f);
        Store<std::uint64_t>(s, 1168, 0);
        Store<float>(s, 1176, (amount + -0.5f) + (amount + -0.5f));
        return;
    }
    const float part = amount + amount;
    if (s[401] == 0) {
        PutConstant(s + 360, part * Load<float>(s, 360));
    } else if (s[401] == 2) {
        Store<float>(s, 376, Load<float>(s, 376) * part);
        Store<float>(s, 380, Load<float>(s, 380) * part);
        Store<std::uint64_t>(s, 384, Load<std::uint64_t>(s, 384) & 0xFFFFFFFFFFull);
    }
}

namespace {

//@own: a float of the parameters times another
void Scale(std::uint8_t* p, std::size_t at, float by) { Store<float>(p, at, Load<float>(p, at) * by); }

// What a subdued glass loses: 0.3 of its refraction's fourth value, half of the edge bleed's, the blur twice as wide, the highlights to 0.4, the
// shadow to 0.6, and the face a little darker.
//@re D DesignLibrary sub_195E79E30
void Subdue(Parameters& parameters, const ParametersContext& context, Seams& seams) {
    std::uint8_t* const p = parameters.Bytes;
    if (p[ParametersRefraction + 52] != 1) {
        Scale(p, ParametersRefraction + 48, 0.7f);
        bool none = Load<float>(p, ParametersRefraction + 48) == 0.0f;
        for (std::size_t at = 0; at < 48; at += 8) none = none && Load<double>(p, ParametersRefraction + at) == 0.0;
        if (none) p[ParametersRefraction + 52] = 1;
    }
    if (p[ParametersEdgeBleed + 105] != 2) Scale(p, ParametersEdgeBleed + 24, 0.5f);
    if (p[ParametersBlur + 40] != 1) Scale(p, ParametersBlur, 2.0f);
    if (p[ParametersHighlights + 268] != 2) Scale(p, ParametersHighlights + 24, 0.4f), Scale(p, ParametersHighlights + 144, 0.4f);
    if (p[ParametersShadow + 144] == 0) {
        Store<double>(p, ParametersShadow + 48, Load<double>(p, ParametersShadow + 48) * 0.6);
        Scale(p, ParametersShadow + 128, 0.6f);
    }
    if (p[ParametersFace + 84] == 1) {
        seams.Hit("Subdued (0x195E79E30): a glass without a face takes the default one, less the same");
        return;
    }
    const std::size_t at = context.Bytes[EnvironmentColorScheme] == 1 ? ParametersFace + 4 : ParametersFace + 8;
    Store<float>(p, at, Load<float>(p, at) + (at == ParametersFace + 4 ? -0.05f : -0.07f));
}

} // namespace

// With the recipe's own flag clear: the flag 4 (subdued) over 2 edits the parameters, 2 alone nothing.
//@re D DesignLibrary sub_195E7D1E4
void ApplyLegacySubvariant(Parameters& parameters, const ParametersContext& context, Seams& seams) {
    const std::uint64_t flags = Load<std::uint64_t>(context.Bytes, ContextFlags);
    if ((flags & 2) == 0) {
        seams.Hit("ApplyLegacySubvariant (0x195E7D1E4): a glass without the flag 2 (sub_195E7B764)");
        return;
    }
    if ((flags & 4) == 0) return;
    const std::uint32_t named = Load<std::uint16_t>(context.Bytes, ContextSubvariant) | (std::uint32_t(context.Bytes[ContextSubvariant + 2]) << 16);
    for (const std::uint32_t kind : {65537u, 65538u, 65539u, 65540u})
        if (SubvariantEqual(named, kind)) return;
    Subdue(parameters, context, seams);
}

//@re D DesignLibrary sub_195EE65EC
bool ClearRecipeParameters(const ParametersContext& context, bool controlCenter, Parameters& result, Seams& seams) {
    Spec spec = DefaultSpec();
    if (controlCenter && TVCondition(context)) {
        RegularBase(spec, context, seams);   // tvOS's schema starts from it (0x1DA52F8AA), the Mac's from ClearSpec
    } else {
        BaseSpec(spec, context, seams);
        ClearSpecModifier(spec, context, seams);
    }
    if (controlCenter) ControlCenterIdiomModifier(spec, context, seams);
    if (ReducedTransparencyCondition(context)) seams.Hit("ClearRecipe: the reduced transparency steps");
    if (IncreaseContrastCondition(context)) seams.Hit("ClearRecipe: the increased contrast steps");
    ApplyAccessibility(spec, context, false, true, true, seams);
    ClearDiffusionAmount(spec, context, seams);
    result = Parameters{};
    if (!GlassSpecToParameters(spec, context, result)) seams.Hit("SpecToParameters: the adaptivity edit sub_195EEBA24 (options bit 8)");
    ApplyPostProcessing(result, context, seams);
    ApplyLegacySubvariant(result, context, seams);
    DisableUncessaryLayers(result, context, seams);
    return seams.Reached.empty();
}

} // namespace Glassier::Material::Recipe
