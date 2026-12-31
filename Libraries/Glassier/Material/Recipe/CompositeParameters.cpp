// GlassCompositeParameters (DesignLibrary sub_195F571E0, 26B131): the ResolvedRecipe of a composite.
// GlassResolveRecipe (sub_195F54CD8) calls it with the Resolved's composite, a dictionary of
// ResolvedComposite.Key to weight; a lone glass has one key of weight one. Judged:
// Glassier-Evidence\Tools\Glass\CompositeParametersCases.py.
//
// On 26B131 (26A434's is sub_23F5A0E7C, of the same arithmetic) the Parameters default is
// swift_once(qword_1EDA39E78, sub_195ED1B80) over dword_1EDA45928; the Parameters are 2189 bytes; the
// ResolvedRecipe's layers and flags are at 2192 and 2200 (2272 and 2280 on 26A434); the Defaults' debug face tint is the
// byte +158 compared with 1 (+54 bit 0 when observed).
#include "RecipeInternal.h"

#include "Material/Recipe/Defaults.h"
#include <Glassier/Material/GlassRecipe.h>
#include "Material/Recipe/IdentityRecipe.h"

#include <cmath>

namespace Glassier::Material::Recipe {

// After the keys are summed (0x195f58370..): the refraction (Parameters +216: inner height, inner
// amount, outer height, outer amount, two distances, the f32 opacity at +48, nil at +52) keeps its
// inner amount at most zero; one whose seven values are then all zero, or one that was nil, is the
// zero refraction with the nil byte set.
//@re D DesignLibrary sub_195F571E0
void NormalizeGlassCompositeRefraction(Parameters& parameters) {
    std::uint8_t* refraction = parameters.Bytes + ParametersRefraction;
    const bool wasNil = refraction[52] == 1;
    double innerHeight = 0.0, innerAmount = 0.0, outerHeight = 0.0, outerAmount = 0.0, distance0 = 0.0,
           distance1 = 0.0;
    float opacity = 0.0f;
    if (!wasNil) {
        innerHeight = Load<double>(refraction, 0);
        innerAmount = Load<double>(refraction, 8);
        outerHeight = Load<double>(refraction, 16);
        outerAmount = Load<double>(refraction, 24);
        distance0 = Load<double>(refraction, 32);
        distance1 = Load<double>(refraction, 40);
        opacity = Load<float>(refraction, 48);
    }
    const double clamped = std::fmin(innerAmount, 0.0);
    std::uint8_t isNil = 0;
    if (innerHeight == 0.0 && clamped == 0.0 && outerHeight == 0.0 && outerAmount == 0.0 && distance0 == 0.0 &&
        distance1 == 0.0 && opacity == 0.0f) {
        isNil = 1;
        innerHeight = innerAmount = outerHeight = outerAmount = distance0 = distance1 = 0.0;
        opacity = 0.0f;
    } else {
        innerAmount = clamped;
    }
    Store<double>(refraction, 0, innerHeight);
    Store<double>(refraction, 8, innerAmount);
    Store<double>(refraction, 16, outerHeight);
    Store<double>(refraction, 24, outerAmount);
    Store<double>(refraction, 32, distance0);
    Store<double>(refraction, 40, distance1);
    Store<float>(refraction, 48, opacity);
    refraction[52] = isNil;
}

// One key of weight one: the recipe's Parameters with the key's platter opacity (+16) are the sum
// whole (the count == 1 and weight == 1.0 branch, no animatable data); then the refraction is
// normalized and the features object takes the layers it disables. The color scheme is dark when the
// signed weight is below zero, the optimization level is the key's (3 means none: 0), the content
// effect the key's.
//@re D DesignLibrary sub_195F571E0
void GlassCompositeParameters(const Parameters& recipe, const CompositeKey& key, const std::uint8_t* features,
                              ResolvedRecipe& result, Seams& seams) {
    std::memset(result.Bytes, 0, sizeof result.Bytes);
    Parameters accumulated = recipe;
    Store<float>(accumulated.Bytes, ParametersPlatterOpacity, key.PlatterOpacity);
    // The Defaults' switch that mixes a debug red into the face (sub_195F7F598): byte +158 of an
    // unobserved singleton, for a named subvariant.
    if (SharedDefaultsSettings().Byte14 == 1 && key.SubvariantTag != 1) {
        seams.Hit("Composer: the Defaults' debug face tint of GlassCompositeParameters (sub_195F7F598)");
    }
    const double signedWeight = key.ColorScheme == 1 ? -1.0 : 1.0;
    std::uint8_t level = key.OptimizationLevel;

    NormalizeGlassCompositeRefraction(accumulated);

    std::uint64_t layers = key.Layers;
    if (features != nullptr) {
        const std::uint64_t disabled = Load<std::uint64_t>(features, 40);
        std::uint64_t kept = key.Layers;
        bool apply = true;
        if (features[32] != 1) {
            kept = Load<std::uint64_t>(features, 24) & key.Layers;
        } else {
            apply = disabled != 0;
        }
        if (apply) {
            const std::uint64_t remaining = kept & ~disabled;
            if ((key.Layers & ~remaining) != 0) {
                seams.Hit("Composer: the layers the features object disables (sub_195F58700)");
            }
            layers = remaining;
        }
    }

    std::memcpy(result.Bytes, accumulated.Bytes, ParametersSize);
    result.Bytes[ResolvedRecipeColorScheme] = signedWeight < 0.0 ? 1 : 0;
    Store<std::uint64_t>(result.Bytes, ResolvedRecipeLayers, layers);
    Store<std::uint64_t>(result.Bytes, ResolvedRecipeFlags, key.Flags);
    result.Bytes[ResolvedRecipeOptimizationLevel] = level == 3 ? 0 : level;
    result.Bytes[ResolvedRecipeContentEffect] = key.ContentEffect;
}

// The key's Parameters from its recipe in its context: a key whose flags have 0x200 (the identity option) runs the
// IdentityRecipe modifier with keep 1 over them (TBZ W22, #9 at 0x195f57cd0; sub_195F12AB4 at 0x195f57ce4) before the
// key's platter opacity is stored.
//@re D DesignLibrary sub_195F571E0
void GlassCompositeKeyParameters(Parameters& recipe, const CompositeKey& key, const ParametersContext& context, Seams& seams) {
    if ((key.Flags & 0x200) != 0) IdentityRecipeModifier(recipe, context, true, seams);
}

// One key of weight one, the key's Parameters from its recipe in `context`.
//@re D DesignLibrary sub_195F571E0
void GlassCompositeParameters(const Parameters& recipe, const CompositeKey& key, const ParametersContext& context,
                              const std::uint8_t* features, ResolvedRecipe& result, Seams& seams) {
    Parameters keyParameters = recipe;
    GlassCompositeKeyParameters(keyParameters, key, context, seams);
    GlassCompositeParameters(keyParameters, key, features, result, seams);
}

} // namespace Glassier::Material::Recipe
