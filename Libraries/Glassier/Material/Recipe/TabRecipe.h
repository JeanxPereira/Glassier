#pragma once

#include <Glassier/Material/RegularRecipe.h>

// The glass of a tab (DesignLibrary's GlassRecipes.TabRecipe, 26B131): regular.subvariant("tab"), kind 18, the selection of a segmented
// control in its navigation morphology. Its Spec schema (opaque type 0x195FD5F44) is RegularBase, then under V1Condition the pre-27 chain
// (RegularDiffusionAmount, Normal or the two Inactive steps) or under V2Condition RegularDiffusionAmount, RegularRecipe.Inactive if inactive,
// the ring shadow and the blur fill written whole with zeros and the two adaptivity steps under their conditions; then
// TabRecipe.ApplyAccessibility. Its Parameters (0x195FD5FDE): ApplyPostProcessing, InactiveHighlights and InactiveDarkSpecular if V2 and
// inactive, DisableUncessaryLayers. Judged: Tools/Glass/TabRecipeCases.py. Notes: DesignLibrary\TabRecipe26B131.md.
namespace Glassier::Material::Recipe {

// _Glass.Subvariant.tab: the regular base 1 with it resolves to kind 18, this recipe (GlassRecipeTable26B131.md).
inline constexpr std::uint16_t GlassSubvariantTab = 17;

// The V2 chain's two SpecSchemaModifier steps: Spec.RingShadow (40 bytes at 1184) and Spec.BlurFill (16 bytes at 1164) set to zero.
void TabRingShadow(Spec& spec);
void TabBlurFill(Spec& spec);

// TabRecipe.ApplyAccessibility: no argument, it reads the context's accessibility word.
void TabApplyAccessibility(Spec& spec, const ParametersContext& context, Seams& seams);

// The recipe whole. False when a seam was reached.
bool TabRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams);

} // namespace Glassier::Material::Recipe
