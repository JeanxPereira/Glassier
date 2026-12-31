// The knob glass of the switch and the slider (ControlRecipe.h): the steps the two recipes add to the regular one's, 26B131.
// Judged: Glassier-Evidence\Tools\Glass\ControlRecipeCases.py.
#include "RegularRecipeInternal.h"

#include "Material/Recipe/ControlRecipe.h"

#include <bit>

namespace Glassier::Material::Recipe {

namespace {

constexpr std::size_t kFaceYcc = 272;

//@own: environment.colorScheme == .dark
bool Dark(const ParametersContext& context) { return context.Bytes[EnvironmentColorScheme] == 1; }

//@own: a Color.Resolved? that is present
void PutColor(std::uint8_t* at, const ResolvedColor& color) {
    Store<ResolvedColor>(at, 0, color);
    at[16] = 0;
}

//@own: a run of zero bytes
void Zero(std::uint8_t* s, std::size_t from, std::size_t to) { std::memset(s + from, 0, to - from); }

} // namespace

// The Spec of the clear glass of a control, the gated looks (sub_195ED53F0 true). It is written whole; what the binary leaves to its
// frame keeps the Spec's own bytes.
//@re D DesignLibrary DesignLibrary_GlassRecipes_ControlClearSpec_Schema_method5
void ControlClearSpec(Spec& spec, const ParametersContext& context, Seams& seams) {
    if (!InactiveDarkSpecularCondition(context)) {
        seams.Hit("ControlClearSpec: the ungated looks");
        return;
    }
    std::uint8_t* s = spec.Bytes;
    const bool dark = Dark(context);
    const bool contrast = (context.Bytes[ContextFlags] & 8) != 0;
    const double pixelLength = Load<double>(context.Bytes, EnvironmentPixelLength);
    const double infinity = std::bit_cast<double>(0x7FF0000000000000ull);
    const float tenth = 0.1f;

    // The backdrop scale 0.25 and the shadow.
    Store<std::uint64_t>(s, 0, 1048576000);
    Zero(s, 8, 24);
    Store<double>(s, 24, 0.25);
    Store<double>(s, 32, 0.0);
    Store<std::uint64_t>(s, 40, 0x3A83126F);
    Zero(s, 48, 82);
    Store<double>(s, 88, 8.0);
    s[145] = 0;
    Store<double>(s, 152, 0.0);
    Store<double>(s, 160, 7.0);
    Store<std::uint64_t>(s, 168, 0x3F80000000000000ull);
    Store<float>(s, 176, 1.0f);
    PutColor(s + 180, ResolvedSRGB(0.0f, 0.0f, 0.0f, 1.0f));
    for (const std::size_t at : {200u, 220u, 632u, 652u, 708u, 728u}) {
        Zero(s, at, at + 16);
        s[at + 16] = 1;
    }
    Store<std::uint64_t>(s, 240, 0);
    s[297] = 0;
    // The blur: a radius of 1.
    Store<std::uint64_t>(s, 304, 0x3F800000);
    Store<float>(s, 312, 0.25f);
    Store<float>(s, 316, 0.6f);
    Store<float>(s, 320, 0.8f);
    Store<float>(s, 324, -10.0f);
    for (const std::size_t at : {328u, 336u, 344u, 352u}) s[at] = 0;
    for (const std::size_t at : {332u, 340u, 348u}) Store<std::uint32_t>(s, at, 0);
    Zero(s, 360, 402);
    Store<std::uint32_t>(s, 404, 0);
    s[408] = 1;
    // The refraction.
    Store<double>(s, 416, 0.1);
    Store<double>(s, 424, 0.0);
    Store<double>(s, 432, 20.0);
    Store<double>(s, 440, -0.15);
    Store<double>(s, 448, -60.0);
    Store<double>(s, 456, infinity);
    Store<double>(s, 464, 0.0);
    Store<double>(s, 472, -infinity);
    Store<double>(s, 480, infinity);
    Store<double>(s, 488, 0.0);
    Store<double>(s, 496, -infinity);
    Store<double>(s, 504, infinity);
    Store<std::uint32_t>(s, 512, 0);
    // The edge bleed.
    Zero(s, 520, 562);
    Zero(s, 568, 584);
    Store<double>(s, 584, 0.35);
    Store<double>(s, 592, 120.0);
    Store<std::uint64_t>(s, 600, 0x3F80000000000000ull);
    Store<float>(s, 608, 1.0f);
    PutColor(s + 612, ResolvedSRGB(0.0f, 0.0f, 0.0f, 0.0f));
    // The face.
    s[669] = dark ? 0 : 1;
    Store<float>(s, 672, 1.0f);
    Store<float>(s, 676, dark ? 0.2f : 0.5f);
    Store<float>(s, 680, dark ? 0.6f : std::bit_cast<float>(0x3F83D70Au));
    Store<float>(s, 684, 1.0f);
    PutColor(s + 688, dark ? ResolvedSRGB(0.0f, 0.0f, 0.0f, contrast ? std::bit_cast<float>(0x3F47AE14u) : 0.0f)
                           : ResolvedSRGB(1.0f, 1.0f, 1.0f, contrast ? 0.85f : 0.4f));
    Store<float>(s, 748, 1.0f);
    Store<float>(s, 752, 1.0f);
    // The highlights: the default ones, with diffuse scales.
    HighlightsDefault(context, s + SpecHighlights, seams);
    Store<float>(s, 1152, 8.0f);
    Store<float>(s, 1156, 0.65f);
    Store<float>(s, 1160, 0.15f);
    Zero(s, 1164, 1180);
    // The ring shadow and the dark specular.
    Store<double>(s, 1184, 8.0);
    Store<double>(s, 1192, 4.0);
    Store<double>(s, 1200, 3.0);
    Store<float>(s, 1208, tenth);
    Store<std::uint64_t>(s, 1216, 0);
    Store<double>(s, 1224, 1.0);
    Store<std::uint64_t>(s, 1232, 0x3FF921FB54442D18ull);
    Store<std::uint64_t>(s, 1240, 0x4000C152382D7365ull);
    Store<double>(s, 1248, 0.5);
    Store<double>(s, 1256, pixelLength * -2.0);
    Store<double>(s, 1264, -0.3);
    Zero(s, 1272, 1288);
    s[1337] = 0;
    Store<std::uint64_t>(s, 1344, 0);
    s[1401] = 0;
    Store<std::uint64_t>(s, 1408, 0);
    s[1465] = 0;
    // The background aberration lensing: none.
    Zero(s, SpecBackgroundAberrationLensing, 1544);
    // The backdrop lensing.
    Store<double>(s, 1544, 0.16);
    Store<double>(s, 1552, -0.2);
    Store<std::uint64_t>(s, 1560, 0);
    Store<std::uint64_t>(s, 1568, 0x3FAAF286BCA1AF28ull);
    Store<std::uint64_t>(s, 1576, 0x3FE1C71C71C71C72ull);
    Store<double>(s, 1584, -0.2);
    Store<double>(s, 1592, 0.0);
    Store<std::uint64_t>(s, 1600, 0xBFD0C152382D7365ull);
    Store<float>(s, 1608, 1.0f);
    Zero(s, 1612, 1664);
    Store<double>(s, 1664, 1.0);
    Store<double>(s, 1672, 0.25);
    // No adaptivity, the SDR adjustment of the gate.
    Zero(s, 1680, 1704);
    Store<std::uint64_t>(s, 1704, 0xFF0000000000ull);
    Zero(s, 1712, 1758);
    Zero(s, SpecSDRAdjustment, 1792);
    Store<float>(s, SpecSDRAdjustment, 1.2f);
    Store<float>(s, SpecSDRAdjustment + 8, 1.0f);
}

// The tint's hue at a quarter of its saturation and a lightness of 0.45 for the shadow; without a tint the accent's blue.
//@re D DesignLibrary DesignLibrary_GlassRecipes_ControlSliderRecipe_anon_SliderSpecModifier_Schema_method5
void SliderSpecModifier(Spec& spec, const ParametersContext& context, Seams& seams) {
    if (!InactiveDarkSpecularCondition(context)) {
        seams.Hit("SliderSpecModifier: the ungated looks");
        return;
    }
    std::uint8_t* s = spec.Bytes;
    if (context.Bytes[EnvironmentTint + 16] != 1) {
        seams.Hit("SliderSpecModifier: an environment with a tint");
        return;
    }
    PutColor(s + 180, MutedColor(ResolvedSRGB(0.0f, std::bit_cast<float>(0x3EF4BC6Au), 1.0f, 1.0f), 0.25f, 0.45f));
    if (s[81] == 2) {
        Store<float>(s, 56, Load<float>(s, 56) * 1.8f);
        Store<float>(s, 60, Load<float>(s, 60) * 1.8f);
        Store<std::uint64_t>(s, 64, Load<std::uint64_t>(s, 64) & 0xFFFFFFFFFFull);
    } else if (s[81] == 0) {
        Store<std::uint64_t>(s, 40, std::bit_cast<std::uint32_t>(Load<float>(s, 40) * 1.8f));
        Zero(s, 48, 82);
    }
    Store<float>(s, 304, 1.0f);
    Store<double>(s, 416, Load<double>(s, 416) * 1.8);
    Store<double>(s, 440, Load<double>(s, 440) + Load<double>(s, 440));
    Zero(s, 1544, 1560);
    Store<std::uint64_t>(s, 1664, 0);
    Store<std::uint64_t>(s, 1568, 0);
    Store<float>(s, 1208, Dark(context) ? 0.4f : 0.15f);
}

// The face over the glass: none of its colour, the backdrop as it is (black 0, white 1, saturation 1, a clear white fill).
//@re D DesignLibrary DesignLibrary_GlassRecipes_anon_ControlParametersModifier_Schema_method5
void ControlParametersModifier(Parameters& parameters, const ParametersContext& context, Seams& seams) {
    if (!InactiveDarkSpecularCondition(context)) {
        seams.Hit("ControlParametersModifier: the ungated highlights");
        return;
    }
    std::uint8_t* p = parameters.Bytes;
    Store<float>(p, 0, 1.0f);
    std::uint8_t* face = p + kFaceYcc;
    Zero(face, 0, 85);
    Store<float>(face, 0, 1.0f);
    Store<float>(face, 8, 1.0f);
    Store<float>(face, 12, 1.0f);
    Store<ResolvedColor>(face, 16, ResolvedSRGB(1.0f, 1.0f, 1.0f, 0.0f));
    face[52] = 1;
    face[72] = 1;
    Store<float>(face, 76, 1.0f);
    Store<float>(face, 80, 1.0f);
}

// The face's black lifted to 0.1. A face that is nil reads as the neutral one, which the control's step never leaves.
//@re D DesignLibrary DesignLibrary_GlassRecipes_ControlSliderRecipe_anon_SliderParametersModifier_Schema_method5
void SliderParametersModifier(Parameters& parameters, const ParametersContext& context, Seams& seams) {
    std::uint8_t* face = parameters.Bytes + kFaceYcc;
    if (!InactiveDarkSpecularCondition(context) || face[84] == 1) {
        seams.Hit("SliderParametersModifier: the ungated highlights, a nil face");
        return;
    }
    Store<float>(face, 4, 0.1f);
}

//@re D DesignLibrary sub_195EE6284
bool ControlRecipeParameters(const ParametersContext& context, bool slider, Parameters& result, Seams& seams) {
    Spec spec = DefaultSpec();
    ControlClearSpec(spec, context, seams);
    if (slider) SliderSpecModifier(spec, context, seams);
    result = Parameters{};
    if (!GlassSpecToParameters(spec, context, result)) seams.Hit("SpecToParameters: the adaptivity edit sub_195EEBA24 (options bit 8)");
    ApplyPostProcessing(result, context, seams);
    ControlParametersModifier(result, context, seams);
    if (slider) SliderParametersModifier(result, context, seams);
    if (InactiveCondition(1, context)) seams.Hit("InactiveHighlights (0x195F25320) and InactiveDarkSpecular (0x195F2599C)");
    if (ReducedTransparencyCondition(context)) seams.Hit("ApplyLegacyAXReducedTransparency");
    DisableUncessaryLayers(result, context, seams);
    return seams.Reached.empty();
}

} // namespace Glassier::Material::Recipe
