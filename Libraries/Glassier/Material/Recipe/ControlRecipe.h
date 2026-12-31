#pragma once

#include <Glassier/Material/RegularRecipe.h>

// The glass of a control's knob (DesignLibrary's GlassRecipes.ControlRecipe and ControlSliderRecipe, 26B131): a clear glass, not the
// regular one. GlassMaterialProvider.Configuration.control (the switch's knob) is GlassRecipeOf's kind 11 (ControlRecipe, builder sub_195EE6284), .slider
// (the slider's) kind 13 (ControlSliderRecipe, sub_195EE6304): the resolve switch of sub_195F4A3EC (Notes: DesignLibrary\GlassRecipeTable26B131.md).
// Their schemas are named by the recipes' opaque types (0x195FC0608 .. 0x195FC0680): the Spec is ControlClearSpec, then
// SliderSpecModifier for the slider; the Parameters are ApplyPostProcessing, ControlParametersModifier, then SliderParametersModifier
// for the slider, the inactive window's steps, the two accessibility steps and DisableUncessaryLayers.
//
// As with the regular recipe, a branch an active window at standard contrast does not reach is a seam.
// Notes: DesignLibrary\GlassControlRecipe26B131.md.
namespace Glassier::Material::Recipe {

inline constexpr std::uint64_t GlassBaseControl = 11;
inline constexpr std::uint64_t GlassBaseSlider = 13;

void ControlClearSpec(Spec& spec, const ParametersContext& context, Seams& seams);
void SliderSpecModifier(Spec& spec, const ParametersContext& context, Seams& seams);
void ControlParametersModifier(Parameters& parameters, const ParametersContext& context, Seams& seams);
void SliderParametersModifier(Parameters& parameters, const ParametersContext& context, Seams& seams);

// The recipe whole, the slider's or the control's. False when a seam was reached.
bool ControlRecipeParameters(const ParametersContext& context, bool slider, Parameters& result, Seams& seams);

} // namespace Glassier::Material::Recipe
