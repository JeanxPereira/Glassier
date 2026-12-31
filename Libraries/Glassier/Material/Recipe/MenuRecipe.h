#pragma once

#include <Glassier/Material/RegularRecipe.h>

// The glass of a menu (DesignLibrary's GlassRecipes.MenuRecipe, 26B131; GlassMaterialProvider.Configuration.menu, GlassRecipeOf's kind 19, builder sub_195EE4C9C): the regular
// glass, its adaptivity set again and the shadow of a window, which the glass draws itself. The steps are the recipe's Spec schema type
// (0x195FC1204). An inactive window's steps are seams, as the regular recipe's; a menu's window always looks active.
// A window's (GlassRecipes.GlassWindowRecipe, its Spec schema type 0x195FC0AC4, its Parameters' the regular recipe's, 0x195FC0AEC): the
// regular base with the subvariant `window`, without the menu's adaptivity.
// Notes: DesignLibrary\GlassMenuRecipe26B131.md.
namespace Glassier::Material::Recipe {

inline constexpr std::uint64_t GlassBaseMenu = 19;
// _Glass.Subvariant.Kind.window (the kinds in order, 0x195FE3CF0).
inline constexpr std::uint16_t GlassSubvariantWindow = 29;

void GlassWindowActiveShadow(Spec& spec, const ParametersContext& context, Seams& seams);

// The recipe whole. False when a seam was reached.
bool MenuRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams);
bool WindowRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams);

} // namespace Glassier::Material::Recipe
