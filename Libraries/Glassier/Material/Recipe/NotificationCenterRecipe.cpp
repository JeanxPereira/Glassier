// A notification's glass (NotificationCenterRecipe.h).
#include "RegularRecipeInternal.h"

#include "Material/Recipe/ClearRecipe.h"
#include <Glassier/Material/NotificationCenterRecipe.h>

namespace Glassier::Material::Recipe {

// The value at +240 goes, 1.0 takes its place as a constant (the byte at +297 cleared).
//@re D DesignLibrary sub_195F1ECC4
void ShadowVibrancy(Spec& spec, const ParametersContext&, Seams&) {
    Store<double>(spec.Bytes, 240, 1.0);
    spec.Bytes[297] = 0;
}

// The Parameters schema (0x195FC11DC): ApplyPostProcessing, ApplyLegacySubvariant, DisableUncessaryLayers (DesignLibrary\GlassRecipeTable26B131.md).
//@re D DesignLibrary sub_195EE4D3C
bool NotificationCenterRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams) {
    Spec spec = DefaultSpec();
    RegularBase(spec, context, seams);
    RegularDiffusionAmount(spec, context, seams);
    ShadowVibrancy(spec, context, seams);
    if (ReducedTransparencyCondition(context)) seams.Hit("ApplyAdaptivityReducedTransparency (0x195EF8020)");
    if (IncreaseContrastCondition(context)) seams.Hit("ApplyAdaptivityIncreasedContrast (0x195EF7D88)");
    ApplyAccessibility(spec, context, false, true, true, seams);
    result = Parameters{};
    if (!GlassSpecToParameters(spec, context, result)) seams.Hit("SpecToParameters: the adaptivity edit sub_195EEBA24 (options bit 8)");
    ApplyPostProcessing(result, context, seams);
    ApplyLegacySubvariant(result, context, seams);
    DisableUncessaryLayers(result, context, seams);
    return seams.Reached.empty();
}

} // namespace Glassier::Material::Recipe
