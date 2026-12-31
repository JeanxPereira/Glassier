#pragma once

#include "Material/Recipe/ClearRecipe.h"
#include <Glassier/Material/RegularRecipe.h>

// The glass of the Dock's hover label (DesignLibrary's GlassRecipes.CartouchePopoverRecipe, 26B131; GlassMaterialProvider.Configuration.cartouchePopover,
// GlassRecipeOf's kind 16, builder sub_195EE5DE4). Its Spec schema (opaque type 0x195FD3F52) is the regular base, RegularDiffusionAmount, the
// accessibility steps and CartouchePopoverRecipe.Refraction (0x195EFCE14); its Parameters (0x195FD3FAE) are ApplyPostProcessing, the inactive
// highlights and dark specular, ApplyLegacySubvariant and DisableUncessaryLayers. The refraction step writes a refraction amount and height of 5
// (Spec bytes 424 and 432). Judged: Tools/Glass/CartouchePopoverRecipeCases.py. Notes: System\Dock26B131.md "The label".
namespace Glassier::Material::Recipe {

inline constexpr std::uint64_t GlassBaseCartouchePopover = 16;

void CartouchePopoverRefraction(Spec& spec, const ParametersContext& context, Seams& seams);

// The recipe whole. False when a seam was reached.
bool CartouchePopoverRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams);

} // namespace Glassier::Material::Recipe
