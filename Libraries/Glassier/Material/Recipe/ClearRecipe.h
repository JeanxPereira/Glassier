#pragma once

#include <Glassier/Material/RegularRecipe.h>

// The clear glass (DesignLibrary's GlassRecipes.ClearRecipe, 26B131; the base 3) and Control Center's tiles (ControlCenterRecipe;
// GlassMaterialProvider.Configuration.controlCenter, the base 8). Both start from ClearSpec, which is BaseSpec and its own Modifier;
// Control Center's adds the idiom's step, here the Mac's. The order of the steps is the recipes' Spec schema types (0x195FC03F8 and
// 0x195FC07B0). As with the regular recipe, a branch an active window at standard contrast does not reach is a seam.
// Notes: System\ControlCenter26B131.md.
namespace Glassier::Material::Recipe {

inline constexpr std::uint64_t GlassBaseClear = 3;
inline constexpr std::uint64_t GlassBaseControlCenter = 8;

void BaseSpec(Spec& spec, const ParametersContext& context, Seams& seams);
void ClearSpecModifier(Spec& spec, const ParametersContext& context, Seams& seams);
void ControlCenterIdiomModifier(Spec& spec, const ParametersContext& context, Seams& seams);
void ClearDiffusionAmount(Spec& spec, const ParametersContext& context, Seams& seams);
// What `.forceSubdued(true)` takes off the parameters (the context flag 4).
void ApplyLegacySubvariant(Parameters& parameters, const ParametersContext& context, Seams& seams);

// The recipe whole, Control Center's or the clear one. False when a seam was reached.
bool ClearRecipeParameters(const ParametersContext& context, bool controlCenter, Parameters& result, Seams& seams);

} // namespace Glassier::Material::Recipe
