#pragma once

#include <Glassier/Material/RegularRecipe.h>

// The glass of a notification (DesignLibrary's GlassRecipes.NotificationCenterRecipe, 26B131; GlassMaterialProvider.Configuration.
// notificationCenter): the regular glass's Spec with its shadow's vibrancy contribution at 1. The steps are the recipe's Spec schema type
// (0x195FC11B4): RegularBase, RegularDiffusionAmount, ShadowVibrancy, then the accessibility steps under their conditions; its Parameters
// schema's (0x195FC11DC) the post-processing, ApplyLegacySubvariant (what forceSubdued takes off) and DisableUncessaryLayers.
// Notes: System\NotificationsLayout26B131.md (section 8).
namespace Glassier::Material::Recipe {

// Configuration.notificationCenter (stored word 0x8000000000000040) resolves to GlassRecipeOf's kind 2 (sub_195F4A3EC; DesignLibrary\
// GlassRecipeTable26B131.md).
inline constexpr std::uint64_t GlassBaseNotificationCenter = 2;

// ShadowVibrancy: the Spec's +240 (which SpecToParameters writes to the shadow's vibrancy contribution) set to 1.
void ShadowVibrancy(Spec& spec, const ParametersContext& context, Seams& seams);

// The recipe whole. False when a seam was reached.
bool NotificationCenterRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams);

} // namespace Glassier::Material::Recipe
