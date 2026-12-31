// The glass at the edge of what has the focus on Apple TV (FocusBorderRecipe.h). Judged: Glassier-Evidence\Tools\Glass\FocusBorderRecipeCases.py.
#include "RegularRecipeInternal.h"

#include <Glassier/Material/FocusBorderRecipe.h>
#include "Material/Recipe/ClearRecipe.h"

#include <cstring>

namespace Glassier::Material::Recipe {

namespace {

//@own: a Color.Resolved? that is present
void PutColor(std::uint8_t* at, const ResolvedColor& color) {
    Store<ResolvedColor>(at, 0, color);
    at[16] = 0;
}

//@own: a run of floats or doubles from `at`
template <typename T, std::size_t N>
void Put(std::uint8_t* at, const T (&values)[N]) { std::memcpy(at, values, sizeof values); }

} // namespace

// A pressed glass halves the shadow's offset, radius and opacity (the role's layers draw no shadow either way).
//@re D DesignLibrary DesignLibrary_GlassRecipes_FocusBorderRecipe_anon_Modifier_Schema_method5
void FocusBorderModifier(Parameters& parameters, const ParametersContext& context, Seams& seams) {
    std::uint8_t* p = parameters.Bytes;
    if (OptionalHighlightsCase(p + ParametersHighlights) == 1) {
        seams.Hit("FocusBorderRecipe.Modifier: over highlights that are nil");
        return;
    }
    alignas(8) std::uint8_t shadow[152] = {};
    const bool pressed = context.Bytes[ContextInteraction] == static_cast<std::uint8_t>(GlassInteraction::Pressed);
    Put(shadow, {0.0, pressed ? 10.0 : 20.0, 1.0, 1.0, 0.0, 1.0, pressed ? 15.0 : 30.0});
    Put(shadow + 56, {0.0f, 1.0f, 1.0f});
    shadow[84] = shadow[104] = shadow[124] = 1;
    Store<float>(shadow, 128, pressed ? 0.15f : 0.3f);
    SetShadow(p, shadow);

    if (p[ParametersBlur + 40] != 1) {
        alignas(8) std::uint8_t blur[40];
        std::memcpy(blur, p + ParametersBlur, sizeof blur);
        Store<float>(blur, 36, 0.0f);
        SetBlur(p, blur);
    }
    if (p[ParametersRefraction + 52] != 1) std::memset(p + ParametersRefraction, 0, 16);

    // The highlights: 75 degrees of the key at 0.9, 90 of the fill at 0.7, each of its own white added to what is under it.
    std::uint8_t* const h = p + ParametersHighlights;
    const ResolvedColor white = ResolvedSRGB(1.0f, 1.0f, 1.0f, 1.0f);
    const auto lobe = [&](std::size_t at, float opacity, double spread, float fill) {
        Store<float>(h, at, opacity);
        Store<double>(h, at + 8, spread);
        Store<double>(h, at + 16, 1.0);
        PutColor(h + at + 44, {white.Red, white.Green, white.Blue, fill});
    };
    lobe(24, 0.9f, 1.3089969389957472, 0.12f);
    lobe(144, 0.7f, 1.5707963267948966, 0.08f);
    std::memset(h + 208, 0, 16);
    h[224] = 1;

    Put(p + ParametersContentLensing, {8.0f, -16.0f, -3.3f, 3.3f, -3.0f, 0.0f});
    Store<double>(p, ParametersContentLensing + 24, 1.5707963267948966);
    Put(p + ParametersContentLensing + 32, {0.0f, 0.0f, 0.0f, 1.0f});
    p[ParametersContentLensing + 48] = 0;

    if (context.Bytes[EnvironmentColorScheme] == 1) Put(p + ParametersContrastEdge, {-0.8f, 0.15f});
    else Put(p + ParametersContrastEdge, {-0.9f, 0.2f});
    Store<double>(p, ParametersContrastEdge + 8, 0.75);
    p[ParametersContrastEdge + 16] = 0;

    Put(p + ParametersInnerGlow, {0.8f, 0.3f});
    Store<double>(p, ParametersInnerGlow + 8, 8.0);
    p[ParametersInnerGlow + 16] = 0;

    Put(p + ParametersRadiosity, {1.0, -0.24, -0.8, 30.0});
    p[ParametersRadiosity + 32] = 0;
}

// The recipe's stored steps: ApplyAccessibility's three bools (00 01 01) and ApplyLegacySubvariant's (00).
//@re D DesignLibrary sub_195EE6130
bool FocusBorderRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams) {
    Spec spec = DefaultSpec();
    RegularBase(spec, context, seams);
    ApplyAccessibility(spec, context, false, true, true, seams);
    result = Parameters{};
    if (!GlassSpecToParameters(spec, context, result)) seams.Hit("SpecToParameters: the adaptivity edit sub_195EEBA24 (options bit 8)");
    FocusBorderModifier(result, context, seams);
    ApplyPostProcessing(result, context, seams);
    if (InactiveCondition(1, context)) seams.Hit("FocusBorderRecipe: DisableInactiveSDR, the window is not the active one");
    ApplyLegacySubvariant(result, context, seams);
    DisableUncessaryLayers(result, context, seams);
    return seams.Reached.empty();
}

} // namespace Glassier::Material::Recipe
