#pragma once

#include <Glassier/Material/RegularRecipe.h>

// The glass of the sidebar (DesignLibrary's GlassRecipes.SidebarRecipe, 26B131): the abutted sidebar of a split view, NSGlassEffectView's
// variant 18 (GlassRecipeOf's tag 32, builder sub_195EE608C). Its Spec schema (opaque type 0x195FD5B3C) is RegularBase, SidebarDiffusionAmount,
// Shadow, Planar and FaceEffect under V2Condition, the two adaptivity steps under their conditions, ApplyAccessibility(false, true, true),
// AXFaceContrast and DisableHighlights under V2Condition; its Parameters (0x195FD5BAE) ApplyPostProcessing, InactiveHighlights and
// InactiveDarkSpecular if inactive, ApplyLegacySubvariant, InactiveFaceEffect if inactive and DisableUncessaryLayers. Every step of its own
// opens with the base word's gate: the tag byte (+40) is 1 << 5 and the first byte (the property: 1 abutted, 0 inspector) is not 2.
// Judged: Tools/Glass/SidebarRecipeCases.py. Notes: Settings\SettingsWindow26B131.md (the sidebar recipe pass).
namespace Glassier::Material::Recipe {

// The base word of the sidebar: the property byte at +280 and the tag byte 0x20 at +320 (the other bytes zero).
inline constexpr std::uint8_t GlassSidebarProperty = 1;
inline constexpr std::uint8_t GlassSidebarTag = 0x20;

// V2Condition (sub_195ED53F0).
bool V2Condition(const ParametersContext& context);

// The Spec steps.
void SidebarDiffusionAmount(Spec& spec, const ParametersContext& context, Seams& seams);
void SidebarShadow(Spec& spec, const ParametersContext& context, Seams& seams);
void SidebarPlanar(Spec& spec, const ParametersContext& context, Seams& seams);
void SidebarFaceEffect(Spec& spec, const ParametersContext& context, Seams& seams);
void SidebarAXFaceContrast(Spec& spec, const ParametersContext& context, Seams& seams);
void SidebarDisableHighlights(Spec& spec, const ParametersContext& context, Seams& seams);

// The Parameters step.
void SidebarInactiveFaceEffect(Parameters& parameters, const ParametersContext& context, Seams& seams);

// The recipe whole. False when a seam was reached.
bool SidebarRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams);

} // namespace Glassier::Material::Recipe
