#pragma once

#include <Glassier/Material/RegularRecipe.h>

#include <cstdint>

// The identity glass (26B131): SwiftUICore's variant option `identity` (0x20000) raises DesignLibrary's context flag 0x200
// (the flags builder sub_195F3F8E0, 0x195f4039c), and with it GlassCompositeParameters (sub_195F571E0, 0x195f57cd0) runs
// the IdentityRecipe modifier over the key's Parameters: the glass keeps its layers and loses its blur, refraction, edge
// bleed, tint and key highlight. Notes: DesignLibrary\GlassIdentity26B131.md.
namespace Glassier::Material::Recipe {

// The context's highlights (sub_195EDA480): the default Spec.Highlights of the context (HighlightsDefault) evaluated at
// the context's dimension scale, as the 269 bytes of a Parameters.Highlights.
void IdentityHighlights(const ParametersContext& context, std::uint8_t* highlights, Seams& seams);

// The context's dark specular (sub_195EDA740): the 56 bytes of a Parameters.DarkSpecular.
void IdentityDarkSpecular(const ParametersContext& context, std::uint8_t* darkSpecular);

// The IdentityRecipe modifier (sub_195F12AB4): a new Parameters built from constants and the context over `parameters`;
// `keep` (1 from the composite) keeps the input's backdrop scale, else 1.0.
void IdentityRecipeModifier(Parameters& parameters, const ParametersContext& context, bool keep, Seams& seams);

} // namespace Glassier::Material::Recipe
