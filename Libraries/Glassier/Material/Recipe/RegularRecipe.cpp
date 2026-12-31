// The regular recipe's parameters(in:): the default Spec through the Spec schema, the conversion,
// then the Parameters schema. The schemas are the regular builder's (sub_195EE4FB8 stores the Spec
// schema [1, 0, 1, 1] and the Parameters schema [1, 1]); the order of their steps is
// read on 26A434, not judged whole on 26B131: the generic
// _Recipe<RegularRecipe> cannot run under the judge, each step is judged alone.
#include "RegularRecipeInternal.h"

namespace Glassier::Material::Recipe {

//@re D DesignLibrary sub_195EE2690
bool RegularRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams) {
    Spec spec = DefaultSpec();
    RegularBase(spec, context, seams);
    const bool tv = TVCondition(context);
    if (!tv) RegularDiffusionAmount(spec, context, seams);
    const bool inactive = InactiveCondition(1, context) && !tv;
    if (inactive) seams.Hit("RegularRecipe.Inactive (0x195F89434): the window is not the active one");
    if (ReducedTransparencyCondition(context)) seams.Hit("ApplyAdaptivityReducedTransparency (0x195EF8020)");
    if (IncreaseContrastCondition(context)) seams.Hit("ApplyAdaptivityIncreasedContrast (0x195EF7D88)");
    ApplyAccessibility(spec, context, false, true, true, seams);
    result = Parameters{};
    if (!GlassSpecToParameters(spec, context, result)) {
        seams.Hit("SpecToParameters: the adaptivity edit sub_195EEBA24 (options bit 8)");
    }
    ApplyPostProcessing(result, context, seams);
    if (inactive) seams.Hit("InactiveHighlights (0x195F25320) and InactiveDarkSpecular (0x195F2599C)");
    DisableUncessaryLayers(result, context, seams);
    return seams.Reached.empty();
}

} // namespace Glassier::Material::Recipe
