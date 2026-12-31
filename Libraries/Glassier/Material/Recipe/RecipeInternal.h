#pragma once

#include <Glassier/Material/SpecToParameters.h>

#include <cstddef>
#include <cstdint>
#include <cstring>

// The functions GlassSpecToParameters calls, each in the byte layout Apple's code reads and writes.
// Notes: DesignLibrary\GlassSpecToParameters.md "Callees".
namespace Glassier::Material::Recipe {

//@own: an unaligned load of a field from a byte image
template <typename T>
T Load(const void* base, std::size_t offset) {
    T value;
    std::memcpy(&value, static_cast<const std::uint8_t*>(base) + offset, sizeof value);
    return value;
}

//@own: an unaligned store of a field into a byte image
template <typename T>
void Store(void* base, std::size_t offset, T value) {
    std::memcpy(static_cast<std::uint8_t*>(base) + offset, &value, sizeof value);
}

// Where the function's context fields sit (Apple's runtime lays the singleton metadata out at
// these offsets; the note's "Input: ParametersContext").
inline constexpr std::size_t EnvironmentPixelLength = 0;
inline constexpr std::size_t EnvironmentDimensions = 136;
inline constexpr std::size_t EnvironmentIdiom = 162;
inline constexpr std::size_t EnvironmentFeatures = 256;
inline constexpr std::size_t ContextFlags = 264;
inline constexpr std::size_t ContextOptions = 272;
inline constexpr std::size_t ContextBase = 280;
inline constexpr std::size_t ContextSubvariant = 322;
inline constexpr std::size_t ContextLayers = 328;

// libsystem_m's powf (RegularSpecSteps.cpp).
float PowF(float x, float y);
// libsystem_m's powf as Apple's code computes it, its tables and its fused steps (ParametersAnimatableGetter.cpp); the
// new code's powf. PowF above is kept for the code that uses it.
float LibmPowF(float x, float y);
// SwiftUI's Color.Resolved.animatableData getter: four floats to four (ParametersAnimatableGetter.cpp).
void ColorResolvedAnimatableData(const float* rgba, float* out4);

// The color matrices of the layers (RecipeColorMatrix.cpp): SwiftUICore's _ColorMatrix product (lhs
// applied after rhs), Color.Resolved's encoded component, and DesignLibrary's YCC adjustment and the
// tint, dodge and burn of a fill (the colors as four linear floats).
struct RecipeColorMatrix;
RecipeColorMatrix Multiply(const RecipeColorMatrix& lhs, const RecipeColorMatrix& rhs);
float Encoded(float value);
RecipeColorMatrix Adjust(const RecipeColorMatrix& self, bool normalized, float black, float white, float saturation,
                         double hue);
RecipeColorMatrix Tint(const RecipeColorMatrix& self, const float* color);
RecipeColorMatrix Dodge(const RecipeColorMatrix& self, const float* color);
RecipeColorMatrix Burn(const RecipeColorMatrix& self, const float* color);

// Where the Parameters keep their sections, with their nil bytes (26B131: the field offset vector of
// GlassMaterialProvider.Parameters, Notes\DesignLibrary\GlassSpecToParameters.md "Output").
inline constexpr std::size_t ParametersPlatterOpacity = 16;
inline constexpr std::size_t ParametersContentOpacity = 20;
inline constexpr std::size_t ParametersShadow = 24;          // nil at +144
inline constexpr std::size_t ParametersBlur = 172;           // nil at +40
inline constexpr std::size_t ParametersRefraction = 216;     // nil at +52
inline constexpr std::size_t ParametersFace = 272;           // nil at +84
inline constexpr std::size_t ParametersEdgeBleed = 360;      // nil when byte +105 is 2
inline constexpr std::size_t ParametersTinting = 468;        // nil at +16
inline constexpr std::size_t ParametersHighlights = 488;     // nil when byte +268 is 2
inline constexpr std::size_t ParametersBlurFill = 760;       // nil at +16
inline constexpr std::size_t ParametersRingShadow = 784;     // nil at +40
inline constexpr std::size_t ParametersDarkSpecular = 832;   // nil at +56
inline constexpr std::size_t ParametersIntelligence = 896;   // nil at +32
inline constexpr std::size_t ParametersBackgroundAberrationLensing = 936; // nil at +48
inline constexpr std::size_t ParametersSDRAdjustment = 992;  // nil at +32
inline constexpr std::size_t ParametersContentLensing = 1032; // nil at +48
inline constexpr std::size_t ParametersBackdropLensing = 1088; // nil at +48
inline constexpr std::size_t ParametersControlContentLensing = 1144; // nil at +24
inline constexpr std::size_t ParametersControlDisplacement = 1176; // nil at +24
inline constexpr std::size_t ParametersContrastEdge = 1208;  // nil at +16
inline constexpr std::size_t ParametersInnerGlow = 1232;     // nil at +16
inline constexpr std::size_t ParametersRadiosity = 1256;     // nil at +32
inline constexpr std::size_t ParametersSiriWave = 1296;      // 348 bytes
inline constexpr std::size_t ParametersDimensionalityHighlights = 1648; // 484 bytes
inline constexpr std::size_t ParametersContourGradient = 2136; // nil at +52

// A closure a Spec number of kind 3 or more carries: its function in the number's first word and
// its context in the second. Glassier's form of the Swift closure: the function writes its result
// through `out` (a double, or a float for a curve) for the point at `point`.
using NumberClosure = void (*)(void* out, const double* point, const void* context);

// The Spec numbers (SpecNumbers.cpp).
double ValueSmoothstep(const std::uint8_t* value, double point);
double ValueEvaluate(const std::uint8_t* value, double point);
float CurveSmoothstep(const std::uint8_t* curve, double point);
float CurveEvaluate(const std::uint8_t* curve, double point);
double AngleLerp(double t, double from, double to);
double AngleValueSmoothstep(const std::uint8_t* value, double point);
double AngleValueEvaluate(const std::uint8_t* value, double point);

// SwiftUI's Angle and Color.Resolved, as far as the recipe uses them (SpecNumbers.cpp).
double AngleAnimatableData(double angle);
double AngleWithAnimatableData(double value);
bool AngleEqual(double lhs, double rhs);
bool ColorResolvedEqual(const float* lhs, const float* rhs);

// The converters of the sub-specs (SpecConverters.cpp).
bool SubvariantEqual(std::uint32_t lhs, std::uint32_t rhs);
bool InactiveDarkSpecularCondition(const ParametersContext& context);
float UnitValue(const ParametersContext& context, std::uint64_t value);
float OrderedUnitValue(std::uint64_t index, const std::uint64_t (&slots)[4], const ParametersContext& context);
void BlurFromSpec(const ParametersContext& context, const std::uint8_t* spec, std::uint8_t* result);
void RefractionFromSpec(const ParametersContext& context, const std::uint8_t* spec, std::uint8_t* result);
void EdgeBleedFromSpec(const ParametersContext& context, const std::uint8_t* spec, std::uint8_t* result);
void LensingFromSpec(const ParametersContext& context, const std::uint8_t* spec, std::uint8_t* result);

// The backdrop scale estimators (BackdropScale.cpp).
struct PerceptualTerms {
    float A, B, C;
};
PerceptualTerms PerceptualFalloff(const std::uint8_t* input, float t);
void BackdropScalePerceptualEstimate(const std::uint8_t* input, std::uint8_t* result);
void BackdropScaleResolutionEstimate(const std::uint8_t* input, std::uint8_t* result);

// The sections' nil values, cases and equalities (Sections.cpp).
void ShadowNil(std::uint8_t* shadow);
void ShadowPresent(std::uint8_t* shadow);
std::uint32_t OptionalShadowCase(const std::uint8_t* shadow);
void HighlightsNil(std::uint8_t* highlights);
std::uint32_t OptionalHighlightsCase(const std::uint8_t* highlights);
void SiriWaveNil(std::uint8_t* siriWave);
void DimensionalityNil(std::uint8_t* dimensionality);
const std::uint8_t* DefaultFaceEffects();
bool YCCEqual(const std::uint8_t* lhs, const std::uint8_t* rhs);
bool ShadowEqual(const std::uint8_t* lhs, const std::uint8_t* rhs);
bool BlurEqual(const std::uint8_t* lhs, const std::uint8_t* rhs);
bool HighlightsEqual(const std::uint8_t* lhs, const std::uint8_t* rhs);
bool LensingEqual(const std::uint8_t* lhs, const std::uint8_t* rhs);
bool DarkSpecularEqual(const std::uint8_t* lhs, const std::uint8_t* rhs);

} // namespace Glassier::Material::Recipe
