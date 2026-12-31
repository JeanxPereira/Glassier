// The menu's glass (MenuRecipe.h). Judged: Glassier-Evidence\Tools\Glass\MenuRecipeCases.py.
#include "RegularRecipeInternal.h"

#include <bit>

#include "Material/Recipe/MenuRecipe.h"

namespace Glassier::Material::Recipe {

// The shadow's opacity, its radius of 24 and its offset of 10 down. The subvariant 30 has a lighter one.
//@re D DesignLibrary DesignLibrary_GlassRecipes_GlassWindowActiveShadow_Schema_method5
void GlassWindowActiveShadow(Spec& spec, const ParametersContext& context, Seams&) {
    std::uint8_t* s = spec.Bytes;
    const bool dark = context.Bytes[EnvironmentColorScheme] == 1;
    const std::uint8_t* tag = context.Bytes + ContextSubvariant;
    const bool lighter = SubvariantEqual(Load<std::uint16_t>(tag, 0) | (std::uint32_t(tag[2]) << 16), 65566);
    const float opacity = dark ? (lighter ? 0.7f : 0.8f) : (lighter ? 0.6f : 0.7f);
    Store<std::uint64_t>(s, 40, std::bit_cast<std::uint32_t>(opacity));
    std::memset(s + 48, 0, 34);
    Store<double>(s, 88, 24.0);
    s[145] = 0;
    Store<double>(s, 152, 0.0);
    Store<double>(s, 160, 10.0);
}

namespace {

// The regular base under a window's shadow, with the regular adaptivity or without it, then the accessibility steps and the Parameters'.
//@own: what the two recipes share
bool Recipe(const ParametersContext& context, bool adaptive, const char* inactive, Parameters& result, Seams& seams) {
    Spec spec = DefaultSpec();
    RegularBase(spec, context, seams);
    RegularDiffusionAmount(spec, context, seams);
    if (InactiveCondition(1, context)) seams.Hit(inactive);
    if (adaptive) RegularBaseAdaptivity(spec, context, seams);
    GlassWindowActiveShadow(spec, context, seams);
    if (ReducedTransparencyCondition(context)) seams.Hit("ApplyAdaptivityReducedTransparency (0x195EF8020)");
    if (IncreaseContrastCondition(context)) seams.Hit("ApplyAdaptivityIncreasedContrast (0x195EF7D88)");
    ApplyAccessibility(spec, context, false, true, true, seams);
    result = Parameters{};
    if (!GlassSpecToParameters(spec, context, result)) seams.Hit("SpecToParameters: the adaptivity edit sub_195EEBA24 (options bit 8)");
    ApplyPostProcessing(result, context, seams);
    DisableUncessaryLayers(result, context, seams);
    return seams.Reached.empty();
}

} // namespace

//@re D DesignLibrary sub_195EE4C9C
bool MenuRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams) {
    return Recipe(context, true, "MenuRecipe.Inactive, AdaptivityInactive and GlassWindowInactiveShadow", result, seams);
}

//@re D DesignLibrary sub_195EE5058
bool WindowRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams) {
    return Recipe(context, false, "GlassWindowRecipe.Inactive and GlassWindowInactiveShadow", result, seams);
}

} // namespace Glassier::Material::Recipe
