#pragma once

#include <Glassier/Material/RegularRecipe.h>

#include <cstdint>

// The Siri glass (DesignLibrary's GlassRecipes.SiriRecipe, 26B131; GlassMaterialProvider.Configuration.siri): the regular glass with
// SiriModifier over its Spec and, over its Parameters, the Siri wave, Siri highlights and contour gradient modifiers and the legacy steps.
// Spec schema 0x195FC1A3C, Parameters schema 0x195FC1A64. Ported for what Spotlight's Campo form asks: no wave, an active window, not
// listening, not compose; every other branch is a seam. Notes: System\Siri26B131.md section 3.
namespace Glassier::Material::Recipe {

// _Glass.siri: DesignLibrary's role 22 (sub_195E783F8), the resolved configuration's base 21 (sub_195F4A3EC). Its layers (sub_195EAE52C,
// judged with the features' byte 1): 0x17806035F, the contour gradient's bit 27 and bit 32 with the regular ones.
inline constexpr std::uint64_t GlassBaseSiri = 21;
inline constexpr std::uint64_t GlassSiriLayers = 0x17806035FULL;

// _Glass.Subvariant.Kind (the kinds in order, 0x195FE3CF0).
inline constexpr std::uint16_t GlassSubvariantSpotlightField = 13;
inline constexpr std::uint16_t GlassSubvariantSearchResults = 14;

void SiriModifier(Spec& spec, const ParametersContext& context, Seams& seams);
void SiriHighlightsModifier(Parameters& parameters, const ParametersContext& context);
void SiriContourGradientModifier(Parameters& parameters, const ParametersContext& context, Seams& seams);

// The recipe whole. False when a seam was reached.
bool SiriRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams);

} // namespace Glassier::Material::Recipe
