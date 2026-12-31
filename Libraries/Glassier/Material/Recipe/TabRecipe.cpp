// The tab's glass (TabRecipe.h). Judged: Glassier-Evidence\Tools\Glass\TabRecipeCases.py.
#include "RegularRecipeInternal.h"

#include <cstring>

#include "Material/Recipe/SidebarRecipe.h"
#include "Material/Recipe/TabRecipe.h"

namespace Glassier::Material::Recipe {

//@re D DesignLibrary DesignLibrary_GlassRecipes_SpecSchemaModifier_Schema_method5
void TabRingShadow(Spec& spec) { std::memset(spec.Bytes + SpecRingShadow, 0, 40); }

//@re D DesignLibrary DesignLibrary_GlassRecipes_SpecSchemaModifier_Schema_method5
void TabBlurFill(Spec& spec) { std::memset(spec.Bytes + SpecBlurFill, 0, 16); }

// sub_195F899A4 and the shape outline, each under its bit of the accessibility word; none of their bodies is ported yet.
//@re D DesignLibrary DesignLibrary_GlassRecipes_TabRecipe_ApplyAccessibility_Schema_method5
void TabApplyAccessibility(Spec&, const ParametersContext& context, Seams& seams) {
    const std::uint64_t flags = Load<std::uint64_t>(context.Bytes, ContextFlags);
    if ((flags & 0x20) != 0) seams.Hit("TabRecipe.ApplyAccessibility (sub_195F899A4): flags 0x20, the 360..416 edit");
    if ((flags & 0x10) != 0) seams.Hit("TabRecipe.ApplyReducedTransparency (0x195F33084): flags 0x10");
    if ((flags & 8) != 0) seams.Hit("TabRecipe.ApplyAccessibility: flags 8, the increased contrast values");
    if ((flags & 0x800000) != 0) seams.Hit("ApplyShapeOutlineBase (sub_195EF77A8) and ApplyShapeOutlineBorders: flags 0x800000");
}

//@re D DesignLibrary sub_195EE8A60
bool TabRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams) {
    Spec spec = DefaultSpec();
    RegularBase(spec, context, seams);
    const bool v2 = V2Condition(context);
    const bool inactive = InactiveCondition(1, context);
    if (!v2) {
        seams.Hit("TabRecipe's V1 chain: Normal (0x195F33380), Inactive (0x195F33728)");
    } else {
        RegularDiffusionAmount(spec, context, seams);
        if (inactive) seams.Hit("RegularRecipe.Inactive (0x195F89434): the window is not the active one");
        TabRingShadow(spec);
        TabBlurFill(spec);
        if (ReducedTransparencyCondition(context)) seams.Hit("ApplyAdaptivityReducedTransparency (0x195EF8020)");
        if (IncreaseContrastCondition(context)) seams.Hit("ApplyAdaptivityIncreasedContrast (0x195EF7D88)");
    }
    TabApplyAccessibility(spec, context, seams);
    result = Parameters{};
    if (!GlassSpecToParameters(spec, context, result)) {
        seams.Hit("SpecToParameters: the adaptivity edit sub_195EEBA24 (options bit 8)");
    }
    ApplyPostProcessing(result, context, seams);
    if (v2 && inactive) seams.Hit("InactiveHighlights (0x195F25320) and InactiveDarkSpecular (0x195F2599C)");
    DisableUncessaryLayers(result, context, seams);
    return seams.Reached.empty();
}

} // namespace Glassier::Material::Recipe
