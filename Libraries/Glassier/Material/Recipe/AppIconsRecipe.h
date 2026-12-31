#pragma once

#include "Material/Recipe/ClearRecipe.h"
#include <Glassier/Material/RegularRecipe.h>

// The glass behind a Dock tile's icon (DesignLibrary's GlassRecipes.AppIconsRecipe, 26B131; the Dock's DockGlassMaterialLayerController
// variant 3 is GlassMaterialProvider.Configuration.appIcons at size minimum with boostWhitePoint, GlassRecipeOf's kind 5, builder
// sub_195EE5D38). Its Spec schema (opaque type 0x195FD4080): RegularBase if V1Condition, ClearSpec if V2Condition, ChicletRecipe's Modifier,
// AppIconsRecipe.AppIconsMac, DiffusionBlur(0.5, 1, 1, 2, false) if V2Condition, ApplyAccessibility(true, true, false), ChicletRecipe's
// IncreasedContrast if IncreaseContrastCondition and V2Condition; its Parameters (0x195FD404C): ChicletRecipe's PostProcess,
// ApplyPostProcessing, ApplyLegacySubvariant, DisableUncessaryLayers. Under V1Condition PostProcess's rebuilt highlights are a seam.
// Judged: Tools/Glass/AppIconsRecipeCases.py. Notes: System\Dock26B131.md "The tile glass".
namespace Glassier::Material::Recipe {

inline constexpr std::uint64_t GlassBaseAppIcons = 5;

// DiffusionBlur's stored floats (lower and upper blur, then the same pair under the context flag 0x4000) and its scale by the pixel length.
struct DiffusionBlurStep {
    float Values[4] = {};
    bool ScaleByPixelLength = false;
};

// The backdrop scale buckets ChicletRecipe's Modifier names (off_1E3F0D2A0): a Swift array of 0.25 and 0.5.
const std::uint8_t* ChicletBackdropScaleBuckets();

void ChicletModifier(Spec& spec, const ParametersContext& context, Seams& seams);
void AppIconsMac(Spec& spec, const ParametersContext& context, Seams& seams);
void DiffusionBlur(Spec& spec, const ParametersContext& context, const DiffusionBlurStep& step, Seams& seams);
void ChicletIncreasedContrast(Spec& spec, const ParametersContext& context, Seams& seams);
void ChicletPostProcess(Parameters& parameters, const ParametersContext& context, Seams& seams);

// The recipe whole. False when a seam was reached.
bool AppIconsRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams);

} // namespace Glassier::Material::Recipe
