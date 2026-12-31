#pragma once

#include "Material/Recipe/ClearRecipe.h"

// The Dock's glass (DesignLibrary's GlassRecipes.DockRecipe, 26B131; GlassMaterialProvider.Configuration.dock, GlassRecipeOf kind 10).
// Its Spec is ClearSpec, then DockRecipe.Phone on the phone idiom or DockRecipe.Other, ClearDiffusionAmount, ApplyAccessibility, then
// ReducedTransparency and IncreasedContrast under their conditions; its Parameters are the notification centre's three steps. Apple TV's home
// screen draws its dock with it too: DockRecipe.TV in Other's place and no ClearDiffusionAmount (24K312).
// Not ported: DockRecipe.Phone (0x195F0E404) and DockAppSwitcherRecipe (subvariant 45); they are seams.
// Notes: System\Dock26B131.md section 5.
namespace Glassier::Material::Recipe {

inline constexpr std::uint64_t GlassBaseDock = 10;

void DockRecipeOther(Spec& spec, const ParametersContext& context, Seams& seams);
void DockRecipeTV(Spec& spec, const ParametersContext& context, Seams& seams);
void DockRecipeReducedTransparency(Spec& spec, const ParametersContext& context, Seams& seams);
void DockRecipeIncreasedContrast(Spec& spec, const ParametersContext& context, Seams& seams);

// The recipe whole. False when a seam was reached.
bool DockRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams);

} // namespace Glassier::Material::Recipe
