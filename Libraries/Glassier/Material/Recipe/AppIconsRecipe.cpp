// The glass behind a Dock tile's icon (AppIconsRecipe.h). Judged: Glassier-Evidence\Tools\Glass\AppIconsRecipeCases.py.
#include "RegularRecipeInternal.h"

#include "Material/Recipe/AppIconsRecipe.h"
#include "Material/Recipe/SidebarRecipe.h"

#include <bit>
#include <cstring>

namespace Glassier::Material::Recipe {

namespace {

//@own: a Color.Resolved? that is present
void PutColor(std::uint8_t* at, const ResolvedColor& color) {
    Store<ResolvedColor>(at, 0, color);
    at[16] = 0;
}

//@own: bytes [from, to) of a Spec cleared
void Zero(std::uint8_t* s, std::size_t from, std::size_t to) { std::memset(s + from, 0, to - from); }

//@own: the Environment's colour scheme is dark
bool Dark(const ParametersContext& context) { return context.Bytes[EnvironmentColorScheme] == 1; }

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

//@own: the context's flags word
std::uint64_t Flags(const ParametersContext& context) { return Load<std::uint64_t>(context.Bytes, ContextFlags); }

//@own: the face's two optional colours absent and its two scales, as the face steps write them after the colour
void PutFaceTail(std::uint8_t* s, std::uint64_t scales) {
    Zero(s, 708, 724);
    s[724] = 1;
    Zero(s, 728, 744);
    s[744] = 1;
    Store<std::uint64_t>(s, 748, scales);
}

} // namespace

// A Swift array: isa, refcount, count 2 at +16, the capacity word 4 at +24, the floats.
//@re D DesignLibrary off_1E3F0D2A0
const std::uint8_t* ChicletBackdropScaleBuckets() {
    struct ArrayImage {
        alignas(16) std::uint8_t Bytes[40];
    };
    static const ArrayImage two = [] {
        ArrayImage image{};
        Store<std::uint64_t>(image.Bytes, 16, 2);
        Store<std::uint64_t>(image.Bytes, 24, 4);
        Store<float>(image.Bytes, 32, 0.25f);
        Store<float>(image.Bytes, 36, 0.5f);
        return image;
    }();
    return two.Bytes;
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_ChicletRecipe_anon_Modifier_Schema_method5
void ChicletModifier(Spec& spec, const ParametersContext& context, Seams&) {
    std::uint8_t* s = spec.Bytes;
    const bool dark = Dark(context);
    const bool brighter = !dark && (Flags(context) & 0x42000) != 0;
    const bool gate = V2Condition(context);
    Zero(s, 1164, 1180);
    Zero(s, 1184, 1212);
    Store<std::uint64_t>(s, 1216, 0);
    if (gate) {
        // The backdrop scale: the resolution estimate over the buckets at 2.0 (tag 2), or 0.25 with the context flag 0x4000.
        if ((Flags(context) & 0x4000) == 0) {
            Store<std::uint64_t>(s, 0, 0x8000000040000000ull);
            Store<const void*>(s, 8, ChicletBackdropScaleBuckets());
        } else {
            Store<std::uint64_t>(s, 0, std::bit_cast<std::uint32_t>(0.25f));
            Store<std::uint64_t>(s, 8, 0);
        }
    } else {
        // The blur by the shape's size: 1.4 at 90 points to 4 at 235, and the refraction's 0.5.
        PutStep(s + 360, 90.0, 235.0, std::bit_cast<float>(0x3FB33333u), 4.0f);
        Store<float>(s, 512, 0.5f);
    }
    Store<double>(s, 440, std::bit_cast<double>(0xBFE4CCCCCCCCCCCDull));
    Store<double>(s, 416, std::bit_cast<double>(0x3FC3333333333333ull));
    Store<double>(s, 488, std::bit_cast<double>(0x3FD6666666666666ull));
    Store<double>(s, 464, std::bit_cast<double>(0x3FC0A3D70A3D70A4ull));
    Zero(s, 520, 562);
    Zero(s, 40, 82);
    Store<float>(s, 672, 1.0f);
    Store<float>(s, 676, dark ? std::bit_cast<float>(0x3D4CCCCDu) : std::bit_cast<float>(0x3DF5C28Fu));
    Store<float>(s, 680, dark ? std::bit_cast<float>(0x3E99999Au) : std::bit_cast<float>(0x3F4CCCCDu));
    Store<float>(s, 684, dark ? std::bit_cast<float>(0x3F4CCCCDu) : std::bit_cast<float>(0x3F99999Au));
    PutColor(s + 688, ResolvedSRGB(0.0f, 0.0f, 0.0f, 0.0f));
    PutFaceTail(s, 0x3F8000003F800000ull);
    if (brighter) Store<float>(s, 680, 1.0f);
    if (gate) {
        Store<std::uint32_t>(s, 912, 0x3F59999Au);
        Store<std::uint32_t>(s, 984, 0x3F59999Au);
    }
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_AppIconsRecipe_AppIconsMac_Schema_method5
void AppIconsMac(Spec& spec, const ParametersContext& context, Seams&) {
    if (!V2Condition(context) || context.Bytes[EnvironmentIdiom] != 1) return;
    std::uint8_t* s = spec.Bytes;
    const bool dark = Dark(context);
    Store<std::uint64_t>(s, 1232, 0x3FFD99CCFCD8D466ull);
    Store<std::uint64_t>(s, 1240, 0x3FFD99CCFCD8D466ull);
    Store<double>(s, 1264, -0.5);
    // The face: xmmword_195FAAC50 dark, xmmword_195FAAC40 light.
    const std::uint32_t face[2][4] = {{0x3F800000u, 0x3E800000u, 0x3F4CCCCDu, 0x3F99999Au}, {0x3F800000u, 0x3D4CCCCDu, 0x3E99999Au, 0x3F4CCCCDu}};
    std::memcpy(s + 672, face[dark ? 1 : 0], 16);
    PutColor(s + 688, ResolvedSRGB(0.0f, 0.0f, 0.0f, 0.0f));
    PutFaceTail(s, dark ? 0x3F8000003F800000ull : 0x3F59999A3F59999Aull);
    if (!dark && (Flags(context) & 0x42000) != 0) Store<std::uint32_t>(s, 680, 0x3F87AE14u);
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_DiffusionBlur_Schema_method5
void DiffusionBlur(Spec& spec, const ParametersContext& context, const DiffusionBlurStep& step, Seams&) {
    if (!V2Condition(context)) return;
    const bool low = (Flags(context) & 0x4000) != 0;
    const float upper = step.Values[low ? 3 : 1];
    const float lower = step.Values[low ? 2 : 0];
    const std::uint8_t* diffusion = context.Bytes + EnvironmentDiffusion;
    const float pixelLength = static_cast<float>(Load<double>(context.Bytes, EnvironmentPixelLength));
    const float scale = step.ScaleByPixelLength ? pixelLength : 1.0f;
    float amount = 0.5f;
    float t = 1.0f;
    if (diffusion[4] != 1) {
        amount = Load<float>(diffusion, 0);
        t = amount <= 0.0f ? 0.0f : amount > 0.5f ? 1.0f : amount + amount;
    }
    const float blur = scale * (lower + (upper - lower) * t);
    std::uint8_t* s = spec.Bytes;
    Store<std::uint64_t>(s, 360, std::bit_cast<std::uint32_t>(blur));
    Zero(s, 368, 400);
    Store<std::uint16_t>(s, 400, 0);
    if (amount > 0.5f) {
        Store<float>(s, 1164, 16.0f);
        Store<std::uint64_t>(s, 1168, 0);
        Store<float>(s, 1176, (amount + -0.5f) + (amount + -0.5f));
    }
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_ChicletRecipe_anon_IncreasedContrast_Schema_method5
void ChicletIncreasedContrast(Spec& spec, const ParametersContext& context, Seams&) {
    if (!V2Condition(context)) return;
    std::uint8_t* s = spec.Bytes;
    Store<std::uint64_t>(s, 676, 0x3F19999A3DCCCCCDull);
    PutColor(s + 688, ResolvedSRGB(0.0f, 0.0f, 0.0f, Dark(context) ? 0.75f : std::bit_cast<float>(0x3EB33333u)));
    Store<std::uint64_t>(s, 772, 0x3F0CCCCD3F0CCCCDull);
}

// The tinting set whole: opacity 1 and distances -1, 0, 0 (xmmword_195FA9180), present. Without the gate the highlights are rebuilt first.
//@re D DesignLibrary DesignLibrary_GlassRecipes_ChicletRecipe_anon_PostProcess_Schema_method5
void ChicletPostProcess(Parameters& parameters, const ParametersContext& context, Seams& seams) {
    if (!V2Condition(context)) seams.Hit("ChicletRecipe.PostProcess: the highlights rebuilt under V1Condition");
    std::uint8_t* p = parameters.Bytes;
    Store<float>(p, ParametersTinting, 1.0f);
    Store<float>(p, ParametersTinting + 4, -1.0f);
    Store<std::uint64_t>(p, ParametersTinting + 8, 0);
    p[ParametersTinting + 16] = 0;
}

// The recipe's stored steps: DiffusionBlur (xmmword_195FA7250, then 0) and ApplyAccessibility's three bools (01 01 00).
//@re D DesignLibrary sub_195EE5D38
bool AppIconsRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams) {
    const bool v2 = V2Condition(context);
    Spec spec = DefaultSpec();
    if (!v2) {
        RegularBase(spec, context, seams);
    } else {
        BaseSpec(spec, context, seams);
        ClearSpecModifier(spec, context, seams);
    }
    ChicletModifier(spec, context, seams);
    AppIconsMac(spec, context, seams);
    if (v2) DiffusionBlur(spec, context, DiffusionBlurStep{{0.5f, 1.0f, 1.0f, 2.0f}, false}, seams);
    ApplyAccessibility(spec, context, true, true, false, seams);
    if (IncreaseContrastCondition(context) && v2) ChicletIncreasedContrast(spec, context, seams);
    result = Parameters{};
    if (!GlassSpecToParameters(spec, context, result)) seams.Hit("SpecToParameters: the adaptivity edit sub_195EEBA24 (options bit 8)");
    ChicletPostProcess(result, context, seams);
    ApplyPostProcessing(result, context, seams);
    ApplyLegacySubvariant(result, context, seams);
    DisableUncessaryLayers(result, context, seams);
    return seams.Reached.empty();
}

} // namespace Glassier::Material::Recipe
