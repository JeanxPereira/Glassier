#pragma once

#include <Glassier/Material/SpecToParameters.h>

#include <cstdint>
#include <string>
#include <vector>

// The steps of DesignLibrary's regular glass recipe (GlassRecipes.RegularRecipe, 26B131) as they
// run for a window that is active, at standard contrast, without reduced transparency, on the Mac:
// the default Spec, the Spec schema's witnesses, and the Parameters schema's witnesses. Each edits a
// byte image in Apple's layout in place, as the witness does (x0 the value, x1 the context).
//
// A branch such a window does not reach is a seam: the step records its name in `Seams` and leaves
// the value as it was. A caller that finds a seam recorded has no Apple result.
namespace Glassier::Material::Recipe {

struct Seams {
    std::vector<std::string> Reached;
    void Hit(const char* name) { Reached.emplace_back(name); }
};

// SwiftUI's _Glass.InteractionState, as the context holds it. Only the focus border and Apple TV's Control Center look at it.
enum class GlassInteraction : std::uint8_t { Idle = 0, Disabled = 1, Rollover = 2, Pressed = 3 };

// Color.Resolved(colorSpace: .sRGB, red:green:blue:opacity:): four linear floats.
struct ResolvedColor {
    float Red, Green, Blue, Opacity;
};
ResolvedColor ResolvedSRGB(float red, float green, float blue, float opacity);
// b * (1 - t) + a * t over the sRGB-encoded components and the opacity, then Color.Resolved again
// (sub_195F7F598).
ResolvedColor ResolvedColorMix(const ResolvedColor& a, double t, const ResolvedColor& b);

// A smoothstep over floats (sub_195ED73F8): the curve is (from, to, low, high) and two optional
// cells (a float and its nil byte at 16/20 and 24/28).
float CurveSmoothstepFloat(const std::uint8_t* curve, float point);

// The Swift arrays of backdrop scale buckets the Spec points at (count at +16, floats from +32):
// three for a pixel above a third of a point, four otherwise.
const std::uint8_t* BackdropScaleBuckets(bool four);

// The default Spec (sub_195EF5020, built once).
const Spec& DefaultSpec();

// The conditions of the recipe's schema.
bool TVCondition(const ParametersContext& context);
bool InactiveCondition(std::uint8_t self, const ParametersContext& context);
bool ReducedTransparencyCondition(const ParametersContext& context);
bool IncreaseContrastCondition(const ParametersContext& context);

// The Spec steps.
void HighlightsDefault(const ParametersContext& context, std::uint8_t* highlights, Seams& seams);
void RegularBaseAnonBase(Spec& spec, const ParametersContext& context, Seams& seams);
void RegularBaseAdaptivity(Spec& spec, const ParametersContext& context, Seams& seams);
void RegularBaseIncreasedDiffusion(Spec& spec, const ParametersContext& context, Seams& seams);
void RegularBase(Spec& spec, const ParametersContext& context, Seams& seams);
void RegularDiffusionAmount(Spec& spec, const ParametersContext& context, Seams& seams);
void ApplyAccessibility(Spec& spec, const ParametersContext& context, bool first, bool second, bool third, Seams& seams);

// The Parameters steps.
void ApplyPostProcessing(Parameters& parameters, const ParametersContext& context, Seams& seams);
void DisableUncessaryLayers(Parameters& parameters, const ParametersContext& context, Seams& seams);

// The regular recipe whole: the Spec schema, SpecToParameters, the Parameters schema. False when a
// seam was reached.
bool RegularRecipeParameters(const ParametersContext& context, Parameters& result, Seams& seams);

} // namespace Glassier::Material::Recipe
