// The Dock's glass (DockRecipe.h), 26B131. Notes: System\Dock26B131.md section 5.
#include "RegularRecipeInternal.h"

#include "Material/Recipe/Defaults.h"
#include "Material/Recipe/DockRecipe.h"
#include <Glassier/Material/FocusBorderRecipe.h>

#include <bit>
#include <cstring>
#include <tuple>

namespace Glassier::Material::Recipe {

namespace {

//@own: a Color.Resolved? that is present
void PutColor(std::uint8_t* at, const ResolvedColor& color) {
    Store<ResolvedColor>(at, 0, color);
    at[16] = 0;
}

//@own: a smoothstep number over an input: from, to, the two outputs, two nil cells, the kind
void PutStep(std::uint8_t* at, double from, double to, float low, float high) {
    Store<double>(at, 0, from);
    Store<double>(at, 8, to);
    Store<float>(at, 16, low);
    Store<float>(at, 20, high);
    std::memset(at + 24, 0, 16);
    at[28] = 1;
    Store<std::uint16_t>(at, 40, 513);
}

//@own: the Environment's colour scheme is dark
bool Dark(const ParametersContext& context) { return context.Bytes[EnvironmentColorScheme] == 1; }

} // namespace

//@re D DesignLibrary DesignLibrary_GlassRecipes_DockRecipe_Other_Schema_method5
void DockRecipeOther(Spec& spec, const ParametersContext& context, Seams&) {
    std::uint8_t* s = spec.Bytes;
    const bool dark = Dark(context), gate = InactiveDarkSpecularCondition(context);
    if (gate) {
        // The blur radius 1.5 as a constant, its refraction and the face.
        Store<std::uint64_t>(s, 360, std::bit_cast<std::uint32_t>(1.5f));
        std::memset(s + 368, 0, 32);
        Store<std::uint16_t>(s, 400, 0);
        Store<double>(s, 440, -0.18);
        Store<double>(s, 416, std::bit_cast<double>(0x3FB47AE147AE147Bull));
    } else {
        PutStep(s + 360, 48.0, 160.0, 2.0f, 3.0f);
        Store<double>(s, 440, -0.42);
        Store<double>(s, 416, std::bit_cast<double>(0x3FC04189374BC6A8ull));
    }
    Store<std::uint64_t>(s, 488, 0x3FDAE147AE147AE1ull);
    Store<std::uint64_t>(s, 464, 0x3FC0A3D70A3D70A4ull);
    Store<float>(s, 512, std::bit_cast<float>(0x3E4CCCCDu));
    if (gate) {
        std::memset(s + 40, 0, 42);
        Store<std::uint64_t>(s, 1232, 0x4000C152382D7365ull);
        if (dark) {
            Store<std::uint64_t>(s, 748, 0x3F4000003F400000ull);
            Store<float>(s, 676, std::bit_cast<float>(0x3D4CCCCDu));
            Store<std::uint64_t>(s, 680, 0x3FA000003F6B851Full);
            PutColor(s + 688, ResolvedSRGB(0.0f, 0.0f, 0.0f, std::bit_cast<float>(0x3CA3D70Au)));
            Store<std::uint32_t>(s, 908, 0x3E800000u);
            Store<std::uint64_t>(s, 912, 0x3F99999A3F733333ull);
        } else {
            Store<float>(s, 676, std::bit_cast<float>(0x3E19999Au));
            Store<std::uint64_t>(s, 680, 0x3FA000003F666666ull);
            PutColor(s + 688, ResolvedSRGB(1.0f, 1.0f, 1.0f, 0.0f));
            Store<std::uint32_t>(s, 912, 0x3F666666u);
        }
    } else {
        // The ungated looks: +40 is a float and the rest to +82 is clear.
        Store<std::uint64_t>(s, 40, dark ? 0x3D4CCCCDull : 0x3E19999Aull);
        std::memset(s + 48, 0, 34);
        if (dark) {
            Store<std::uint64_t>(s, 676, 0x3F6666663D99999Aull);
            PutColor(s + 688, ResolvedSRGB(0.0f, 0.0f, 0.0f, std::bit_cast<float>(0x3DCCCCCDu)));
            Store<std::uint32_t>(s, 908, 0x3E99999Au);
            Store<std::uint64_t>(s, 912, 0x3FA666663F99999Aull);
        } else {
            Store<float>(s, 676, std::bit_cast<float>(0x3E19999Au));
            Store<std::uint64_t>(s, 680, 0x3F8666663F666666ull);
            PutColor(s + 688, ResolvedSRGB(1.0f, 1.0f, 1.0f, std::bit_cast<float>(0x3DCCCCCDu)));
            Store<std::uint32_t>(s, 908, 0x3F266666u);
            Store<std::uint64_t>(s, 912, 0x3F99999A3F800000ull);
        }
    }
    // The key light's tail: all but the light gated look write the three flags, then the key's face is copied to the fill's.
    if (!(gate && !dark)) {
        std::memset(s + 920, 0, 16);
        s[936] = 1;
        std::memset(s + 940, 0, 16);
        s[956] = 1;
        std::memset(s + 960, 0, 16);
        s[976] = 1;
    }
    std::memmove(s + 980, s + 908, 69);
}

// Apple TV's step (24K312, 0x1DA46B788): the highlights whole, those of the dark scheme whatever the scheme (sub_1DA44BBC8 told dark). Judged
// on the tvOS image: Glassier-Evidence\Tools\Glass\TvRecipeCases.py.
//@re D DesignLibrary DesignLibrary_GlassRecipes_DockRecipe_TV_Schema_method5
void DockRecipeTV(Spec& spec, const ParametersContext&, Seams&) {
    HighlightsDefaultTV(spec.Bytes + SpecHighlights, true);
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_DockRecipe_ReducedTransparency_Schema_method5
void DockRecipeReducedTransparency(Spec& spec, const ParametersContext& context, Seams&) {
    if (!InactiveDarkSpecularCondition(context) || Dark(context)) return;
    Store<std::uint64_t>(spec.Bytes, 676, 0x3F6B851F3ECCCCCDull);
    PutColor(spec.Bytes + 688, ResolvedSRGB(1.0f, 1.0f, 1.0f, std::bit_cast<float>(0x3DCCCCCDu)));
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_DockRecipe_IncreasedContrast_Schema_method5
void DockRecipeIncreasedContrast(Spec& spec, const ParametersContext& context, Seams&) {
    if (!InactiveDarkSpecularCondition(context)) return;
    std::uint8_t* s = spec.Bytes;
    if (Dark(context)) {
        Store<std::uint64_t>(s, 676, 0x3F2666663DCCCCCDull);
        PutColor(s + 688, ResolvedSRGB(0.0f, 0.0f, 0.0f, std::bit_cast<float>(0x3E19999Au)));
    } else {
        Store<std::uint64_t>(s, 676, 0x3F3333333E000000ull);
        PutColor(s + 688, ResolvedSRGB(1.0f, 1.0f, 1.0f, std::bit_cast<float>(0x3DF5C28Fu)));
    }
    Store<std::uint64_t>(s, 772, 0x3F4000003F400000ull);
}

// The Spec schema (0x195FC091C) and the Parameters schema (0x195FC0944).
//@re D DesignLibrary sub_195EE52E8
bool DockRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams) {
    Spec spec = DefaultSpec();
    BaseSpec(spec, context, seams);
    ClearSpecModifier(spec, context, seams);
    if (context.Bytes[EnvironmentIdiom] == 2) seams.Hit("DockRecipe.Phone (0x195F0E404)");
    else if (context.Bytes[EnvironmentIdiom] == GlassIdiomTV) DockRecipeTV(spec, context, seams);
    else DockRecipeOther(spec, context, seams);
    if (context.Bytes[EnvironmentIdiom] != GlassIdiomTV) ClearDiffusionAmount(spec, context, seams);   // tvOS's schema has no such step (0x1DA52FAEC)
    ApplyAccessibility(spec, context, true, true, true, seams);   // the builder stores 01 01 01
    if (ReducedTransparencyCondition(context)) DockRecipeReducedTransparency(spec, context, seams);
    if (IncreaseContrastCondition(context)) DockRecipeIncreasedContrast(spec, context, seams);
    result = Parameters{};
    if (!GlassSpecToParameters(spec, context, result)) seams.Hit("SpecToParameters: the adaptivity edit sub_195EEBA24 (options bit 8)");
    ApplyPostProcessing(result, context, seams);
    ApplyLegacySubvariant(result, context, seams);
    DisableUncessaryLayers(result, context, seams);
    return seams.Reached.empty();
}

} // namespace Glassier::Material::Recipe
