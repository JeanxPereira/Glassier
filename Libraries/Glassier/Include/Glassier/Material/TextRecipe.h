#pragma once

#include <Glassier/Material/RegularRecipe.h>

#include <optional>

// The glass of a text (DesignLibrary's GlassRecipes.TextRegularRecipe, 26B131; _GlassVariant.text), as the lock screen's clock wears it.
// Without a frost factor the LegacyFrosted TextSpec, with one a mix from the clear spec (0) to the frosted one (1); V2TextDefaults goes over
// each, and it is turned into Parameters. It has no Spec: the TextSpec is a value of its own. The Parameters do not read the colour scheme. Notes: System\LockScreenClockGlass26B131.md.
namespace Glassier::Text {
class FontFace;
}

namespace Glassier::Material::Recipe {

// The configuration's stored word of `.text` (0: no frost factor) resolves to GlassRecipeOf's kind 0.
inline constexpr std::uint64_t GlassBaseText = 0;

// DesignLibrary's TextDimensions: the weight and the height of the environment's font, each 0 to 1, and its size in points.
struct GlassTextDimensions {
    double Weight = 0.0;
    double Height = 0.0;
    double PointSize = 0.0;
};
// Of a face at its variation: wght from 110 over 750, HGHT's place in its range (0 for a face without the axis).
GlassTextDimensions GlassTextDimensionsOf(const Text::FontFace& face, double pointSize);

// The recipe whole. False when a seam was reached.
bool TextRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams);

} // namespace Glassier::Material::Recipe
