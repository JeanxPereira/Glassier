// The sidebar's glass (SidebarRecipe.h). Judged: Glassier-Evidence\Tools\Glass\SidebarRecipeCases.py.
#include "RegularRecipeInternal.h"

#include <bit>
#include <cmath>

#include "Material/Recipe/ClearRecipe.h"
#include "Material/Recipe/SidebarRecipe.h"

namespace Glassier::Material::Recipe {

namespace {

// The Spec's face block and the numbers the sidebar's steps write beside it.
constexpr std::size_t SpecFaceFill = 600;
constexpr std::size_t SpecPlanarGradient = 608;
constexpr std::size_t SpecFaceOpacity = 672;
constexpr std::size_t SpecFaceBlack = 676;
constexpr std::size_t SpecFaceWhite = 680;
constexpr std::size_t SpecFaceSaturation = 684;
constexpr std::size_t SpecFaceColour = 688;
// The Parameters' face block (ParametersFace 272, 84 bytes) and its nil byte.
constexpr std::size_t ParametersFaceNil = 356;
// Environment.layoutDirection (field 1, the slot at +20 of its metadata) and the Environment's u64 at 200 (field 26, +120).
constexpr std::size_t EnvironmentLayoutDirection = 8;
constexpr std::size_t EnvironmentThirdValue = 200;

//@own: the gate every step of the sidebar opens with, the base word's tag byte and its property byte
bool Gated(const ParametersContext& context) {
    const std::uint8_t* base = context.Bytes + ContextBase;
    return (base[40] & 0xE0) == 0x20 && base[0] != 2;
}

//@own: the Equatable comparison of the environment's ColorScheme with .dark
bool Dark(const ParametersContext& context) { return context.Bytes[EnvironmentColorScheme] == 1; }

//@own: a Color.Resolved the way the Spec's face keeps it, four floats in order
void PutFaceColour(std::uint8_t* spec, const ResolvedColor& colour) { Store<ResolvedColor>(spec, SpecFaceColour, colour); }

} // namespace

//@re D DesignLibrary DesignLibrary_GlassRecipes_V2Condition_SchemaCondition_method3
bool V2Condition(const ParametersContext& context) { return InactiveDarkSpecularCondition(context); }

// With the gate on and a diffusion that is not 0.5: from 0.5 up, t = clamp(2 (d - 0.5)) moves the blur fill pair and its third
// number toward (1 - t) and the face colour toward white (black in dark) at opacity 0.5; from 0.5 down, t = clamp(2 d) moves
// the pair toward its 0.75 and the third toward 0.25.
//@re D DesignLibrary DesignLibrary_GlassRecipes_SidebarRecipe_anon_SidebarDiffusionAmount_Schema_method5
void SidebarDiffusionAmount(Spec& spec, const ParametersContext& context, Seams&) {
    if (!V2Condition(context)) return;
    const std::uint8_t* diffusion = context.Bytes + EnvironmentDiffusion;
    if (diffusion[4] == 1) return;
    const float amount = Load<float>(diffusion, 0);
    if (!(std::fabs(amount + -0.5f) >= std::bit_cast<float>(0x39B504F3u))) return;
    const bool dark = Dark(context);
    std::uint8_t* s = spec.Bytes;
    const float pairX = Load<float>(s, 1168);
    const float pairY = Load<float>(s, 1172);
    const float third = Load<float>(s, 1176);
    if (amount >= 0.5f) {
        double t = (static_cast<double>(amount) + -0.5) + (static_cast<double>(amount) + -0.5);
        t = t >= 0.0 ? t : 0.0;
        t = t > 1.0 ? 1.0 : t;
        const float rest = static_cast<float>(1.0 - t);
        const float part = static_cast<float>(t);
        Store<float>(s, 1176, third * rest + part);
        Store<float>(s, 1168, pairX * part + pairX * rest);
        Store<float>(s, 1172, pairY * rest + pairY * part);
        if (s[704] != 1) {
            const ResolvedColor face = Load<ResolvedColor>(s, SpecFaceColour);
            const ResolvedColor target = dark ? ResolvedSRGB(0.0f, 0.0f, 0.0f, 0.5f) : ResolvedSRGB(1.0f, 1.0f, 1.0f, 0.5f);
            PutFaceColour(s, ResolvedColorMix(target, t, face));
            s[704] = 0;
        }
        const float black = Load<float>(s, SpecFaceBlack);
        const float from = dark ? std::bit_cast<float>(0x3E19999Au) : black;
        Store<float>(s, SpecFaceBlack, from * part + black * rest);
        return;
    }
    double t = static_cast<double>(amount) + static_cast<double>(amount);
    t = t > 1.0 ? 1.0 : t;
    t = t >= 0.0 ? t : 0.0;
    const float rest = static_cast<float>(1.0 - t);
    const float part = static_cast<float>(t);
    Store<float>(s, 1176, rest * 0.25f + third * part);
    Store<float>(s, 1168, pairX * part + (pairX * 0.75f) * rest);
    Store<float>(s, 1172, pairY * part + (pairY * 0.75f) * rest);
}

// The shadow falls toward the content: its x offset is +1 for the abutted sidebar (property 1) in a left-to-right layout, -1 for the
// inspector, each flipped for right-to-left; the Value at +88 is released (Swift's ARC has no counterpart here) and cleared.
//@re D DesignLibrary DesignLibrary_GlassRecipes_SidebarRecipe_anon_Shadow_Schema_method5
void SidebarShadow(Spec& spec, const ParametersContext& context, Seams&) {
    if (!Gated(context)) return;
    std::uint8_t* s = spec.Bytes;
    const bool rightToLeft = context.Bytes[EnvironmentLayoutDirection] == 1;
    const bool notAbutted = context.Bytes[ContextBase] != 1;
    Store<std::uint64_t>(s, 88, 0);
    s[145] = 0;
    Store<double>(s, 152, (notAbutted != rightToLeft) ? -1.0 : 1.0);
    Store<std::uint64_t>(s, 160, 0);
}

// The planar look: the Spec's object at +40 (released, no counterpart here) and its numbers cleared, the +608 number 1.5.
//@re D DesignLibrary DesignLibrary_GlassRecipes_SidebarRecipe_anon_Planar_Schema_method5
void SidebarPlanar(Spec& spec, const ParametersContext& context, Seams&) {
    if (!Gated(context)) return;
    std::uint8_t* s = spec.Bytes;
    Store<std::uint64_t>(s, 772, 0);
    Store<std::uint32_t>(s, 512, 0);
    std::memset(s + 40, 0, 16);
    std::memset(s + 56, 0, 16);
    std::memset(s + 66, 0, 16);
    Store<std::uint32_t>(s, SpecPlanarGradient, std::bit_cast<std::uint32_t>(1.5f));
    Store<std::uint32_t>(s, 1208, 0);
    Store<std::uint64_t>(s, 1224, 0);
}

// The face effect of the sidebar: opacity 1, the two looks (dark, light) of its black, white, saturation and fills, and its
// colour by the accessibility options 0x18.
//@re D DesignLibrary DesignLibrary_GlassRecipes_SidebarRecipe_anon_FaceEffect_Schema_method5
void SidebarFaceEffect(Spec& spec, const ParametersContext& context, Seams&) {
    if (!Gated(context)) return;
    std::uint8_t* s = spec.Bytes;
    const bool dark = Dark(context);
    const bool accessible = (Load<std::uint64_t>(context.Bytes, ContextOptions) & 0x18) != 0;
    ResolvedColor colour;
    if (dark) colour = accessible ? ResolvedSRGB(0.0f, 0.0f, 0.0f, std::bit_cast<float>(0x3F19999Au)) : ResolvedSRGB(0.0f, 0.0f, 0.0f, 0.0f);
    else colour = accessible ? ResolvedSRGB(1.0f, 1.0f, 1.0f, std::bit_cast<float>(0x3F4CCCCDu)) : ResolvedSRGB(1.0f, 1.0f, 1.0f, std::bit_cast<float>(0x3E4CCCCDu));
    Store<std::uint32_t>(s, SpecFaceOpacity, std::bit_cast<std::uint32_t>(1.0f));
    if (dark) {
        Store<std::uint64_t>(s, SpecFaceBlack, 0x3F0000003DCCCCCDull);
        Store<std::uint32_t>(s, SpecFaceSaturation, 1058642330);
    } else {
        Store<std::uint32_t>(s, SpecFaceBlack, 1053609165);
        Store<std::uint64_t>(s, SpecFaceWhite, 0x3F99999A3F83D70Aull);
    }
    PutFaceColour(s, colour);
    s[704] = 0;
    Store<std::uint64_t>(s, 708, 0);
    Store<std::uint64_t>(s, 716, 0);
    s[724] = 1;
    Store<std::uint64_t>(s, 728, 0);
    Store<std::uint64_t>(s, 736, 0);
    s[744] = 1;
    if (dark) {
        Store<std::uint64_t>(s, 748, 0x3F8000003F800000ull);
        Store<std::uint32_t>(s, SpecFaceFill, 1036831949);
    } else {
        const float both = Load<std::uint64_t>(context.Bytes, EnvironmentThirdValue) == 2 ? 1.0f : std::bit_cast<float>(0x3F59999Au);
        Store<float>(s, 748, both);
        Store<float>(s, 752, both);
        Store<std::uint64_t>(s, SpecFaceFill, 0x3F6666663F400000ull);
    }
}

// Increased contrast of the reduced transparency's kind (options 0x10) in a light scheme: the face's black and white 0.7 and 0.9
// and its colour white at 0.75.
//@re D DesignLibrary DesignLibrary_GlassRecipes_SidebarRecipe_anon_AXFaceContrast_Schema_method5
void SidebarAXFaceContrast(Spec& spec, const ParametersContext& context, Seams&) {
    if (!Gated(context) || (context.Bytes[ContextOptions] & 0x10) == 0 || Dark(context)) return;
    std::uint8_t* s = spec.Bytes;
    Store<std::uint64_t>(s, SpecFaceBlack, 0x3F6666663F333333ull);
    PutFaceColour(s, ResolvedSRGB(1.0f, 1.0f, 1.0f, 0.75f));
    s[704] = 0;
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_SidebarRecipe_anon_DisableHighlights_Schema_method5
void SidebarDisableHighlights(Spec& spec, const ParametersContext& context, Seams&) {
    if (!Gated(context)) return;
    Store<std::uint64_t>(spec.Bytes, 772, 0);
    Store<std::uint32_t>(spec.Bytes, 1152, 0);
}

// An inactive sidebar's face: the face block of the Parameters set to the look's four numbers (opacity, black, white, saturation),
// its colour (nothing in dark, white at 0.2 in light), the two fills' flags and the dark numbers 1.0 or 0.85, and present. The
// binary first compares a face built from the same values with the global default face effects and clears the block when they
// are equal; the default's opacity (flt_1EDA46304) is not 1.0, so the comparison is a seam only where it would be.
//@re D DesignLibrary DesignLibrary_GlassRecipes_SidebarRecipe_InactiveFaceEffect_Schema_method5
void SidebarInactiveFaceEffect(Parameters& parameters, const ParametersContext& context, Seams& seams) {
    if (!V2Condition(context) || (Load<std::uint64_t>(context.Bytes, ContextOptions) & 0x18) != 0) return;
    if (Load<float>(DefaultFaceEffects(), 0) == 1.0f) {
        seams.Hit("SidebarRecipe.InactiveFaceEffect: the default face effects' opacity is 1.0 (the comparison sub_195ED7DB4)");
        return;
    }
    std::uint8_t* p = parameters.Bytes;
    const bool dark = Dark(context);
    const float row[4] = {1.0f, dark ? std::bit_cast<float>(0x3DCCCCCDu) : std::bit_cast<float>(0x3ECCCCCDu),
                          dark ? std::bit_cast<float>(0x3F000000u) : std::bit_cast<float>(0x3F83D70Au),
                          dark ? std::bit_cast<float>(0x3F19999Au) : std::bit_cast<float>(0x3F99999Au)};
    const ResolvedColor colour = dark ? ResolvedSRGB(0.0f, 0.0f, 0.0f, 0.0f) : ResolvedSRGB(1.0f, 1.0f, 1.0f, std::bit_cast<float>(0x3E4CCCCDu));
    const float last = dark ? 1.0f : std::bit_cast<float>(0x3F59999Au);
    std::memcpy(p + ParametersFace, row, sizeof row);
    Store<ResolvedColor>(p, 288, colour);
    std::memset(p + 304, 0, 16);
    Store<std::uint64_t>(p, 320, 0x100000000ull);
    std::memset(p + 328, 0, 16);
    Store<std::uint64_t>(p, 344, std::uint64_t{std::bit_cast<std::uint32_t>(last)} << 32 | 1);
    Store<float>(p, 352, last);
    p[ParametersFaceNil] = 0;
}

//@re D DesignLibrary sub_195EE608C
bool SidebarRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams) {
    Spec spec = DefaultSpec();
    RegularBase(spec, context, seams);
    SidebarDiffusionAmount(spec, context, seams);
    SidebarShadow(spec, context, seams);
    if (V2Condition(context)) {
        SidebarPlanar(spec, context, seams);
        SidebarFaceEffect(spec, context, seams);
    }
    if (ReducedTransparencyCondition(context)) seams.Hit("ApplyAdaptivityReducedTransparency (0x195EF8020)");
    if (IncreaseContrastCondition(context)) seams.Hit("ApplyAdaptivityIncreasedContrast (0x195EF7D88)");
    ApplyAccessibility(spec, context, false, true, true, seams);
    if (V2Condition(context)) {
        SidebarAXFaceContrast(spec, context, seams);
        SidebarDisableHighlights(spec, context, seams);
    }
    result = Parameters{};
    if (!GlassSpecToParameters(spec, context, result)) seams.Hit("SpecToParameters: the adaptivity edit sub_195EEBA24 (options bit 8)");
    ApplyPostProcessing(result, context, seams);
    const bool inactive = InactiveCondition(1, context);
    if (inactive) seams.Hit("InactiveHighlights (0x195F25320) and InactiveDarkSpecular (0x195F2599C)");
    // ApplyLegacySubvariant's stored Bool is not read for this recipe (the port takes it false, which the subdued flag 4 would show).
    if ((Load<std::uint64_t>(context.Bytes, ContextFlags) & 4) != 0) seams.Hit("SidebarRecipe: ApplyLegacySubvariant's stored Bool with the subdued flag 4");
    ApplyLegacySubvariant(result, context, seams);
    if (inactive) SidebarInactiveFaceEffect(result, context, seams);
    DisableUncessaryLayers(result, context, seams);
    return seams.Reached.empty();
}

} // namespace Glassier::Material::Recipe
