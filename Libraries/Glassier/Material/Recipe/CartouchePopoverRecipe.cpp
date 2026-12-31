// The glass of the Dock's hover label (CartouchePopoverRecipe.h). Judged: Glassier-Evidence\Tools\Glass\CartouchePopoverRecipeCases.py.
#include "RegularRecipeInternal.h"

#include "Material/Recipe/CartouchePopoverRecipe.h"

namespace Glassier::Material::Recipe {

// The refraction's amount and height, 5 and 5.
//@re D DesignLibrary DesignLibrary_GlassRecipes_CartouchePopoverRecipe_anon_Refraction_Schema_method5
void CartouchePopoverRefraction(Spec& spec, const ParametersContext&, Seams&) {
    Store<double>(spec.Bytes, 424, 5.0);
    Store<double>(spec.Bytes, 432, 5.0);
}

//@re D DesignLibrary sub_195EE5DE4
bool CartouchePopoverRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams) {
    Spec spec = DefaultSpec();
    RegularBase(spec, context, seams);
    RegularDiffusionAmount(spec, context, seams);
    ApplyAccessibility(spec, context, false, true, true, seams);
    CartouchePopoverRefraction(spec, context, seams);
    result = Parameters{};
    if (!GlassSpecToParameters(spec, context, result)) seams.Hit("SpecToParameters: the adaptivity edit sub_195EEBA24 (options bit 8)");
    ApplyPostProcessing(result, context, seams);
    if (InactiveCondition(1, context)) seams.Hit("InactiveHighlights (0x195F25320) and InactiveDarkSpecular (0x195F2599C)");
    ApplyLegacySubvariant(result, context, seams);
    DisableUncessaryLayers(result, context, seams);
    return seams.Reached.empty();
}

} // namespace Glassier::Material::Recipe
