#pragma once

#include <Glassier/Material/RegularRecipe.h>

// The glass at the edge of what has the focus on Apple TV (DesignLibrary's GlassRecipes.FocusBorderRecipe, 26B131, GlassRecipeOf's kind 7,
// builder sub_195EE6130): the rim an app's icon and a poster take, drawn over them. It has no backdrop: the role's layers are an inner glow,
// the two highlights apart and a dark edge for contrast. tvOS 27.3 (24K312, 0x1DA46D208) stores the same constants.
//
// Its Spec schema (0x195FD4C5A): RegularBase, ApplyAccessibility(false, true, true); its Parameters (0x195FD4C6C): Modifier,
// ApplyPostProcessing, DisableInactiveSDR under InactiveCondition(true), ApplyLegacySubvariant(false), DisableUncessaryLayers.
// Judged: Tools/Glass/FocusBorderRecipeCases.py.
namespace Glassier::Material::Recipe {

inline constexpr std::uint64_t GlassBaseFocusBorder = 7;
// The Environment's idiom of Apple TV, and the layers the compositor lets the role have: the content (bit 8), the highlights (9), the inner
// glow (14), the contrast edge (15), and bits 16 and 18, which the compositor never asks for.
inline constexpr std::uint8_t GlassIdiomTV = 4;
inline constexpr std::uint64_t GlassFocusBorderLayers = 0x5C300;

void FocusBorderModifier(Parameters& parameters, const ParametersContext& context, Seams& seams);

// The recipe whole. False when a seam was reached.
bool FocusBorderRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams);

} // namespace Glassier::Material::Recipe
