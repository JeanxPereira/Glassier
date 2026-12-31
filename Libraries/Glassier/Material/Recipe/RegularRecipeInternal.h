#pragma once

#include "RecipeInternal.h"

#include <Glassier/Material/RegularRecipe.h>

// The offsets the regular recipe's steps read and write, and the setters of the Parameters'
// optionals they write through.
namespace Glassier::Material::Recipe {

// The Spec (the field-offset vector of GlassMaterialProvider.Spec).
inline constexpr std::size_t SpecShadow = 16;
inline constexpr std::size_t SpecBlur = 304;
inline constexpr std::size_t SpecRefraction = 416;
inline constexpr std::size_t SpecEdgeBleed = 520;
inline constexpr std::size_t SpecFaceEffect = 672;
inline constexpr std::size_t SpecHighlights = 760;
inline constexpr std::size_t SpecBlurFill = 1164;
inline constexpr std::size_t SpecRingShadow = 1184;
inline constexpr std::size_t SpecDarkSpecular = 1224;
inline constexpr std::size_t SpecIntelligence = 1272;
inline constexpr std::size_t SpecBackgroundAberrationLensing = 1472;
inline constexpr std::size_t SpecContentLensing = 1616;
inline constexpr std::size_t SpecAdaptivity = 1680;
inline constexpr std::size_t SpecSDRAdjustment = 1760;

// More of the context.
inline constexpr std::size_t EnvironmentColorScheme = 9;
inline constexpr std::size_t EnvironmentDiffusion = 184;
inline constexpr std::size_t EnvironmentBackgroundContent = 200;
inline constexpr std::size_t ContextFrost = 336;
inline constexpr std::size_t ContextContentEffect = 337;
inline constexpr std::size_t ContextInteraction = 338;   // _Glass.InteractionState, one byte: GlassInteraction

// The environment's tint, a Color.Resolved?.
inline constexpr std::size_t EnvironmentTint = 12;

// A colour's hue at `saturation` of its saturation and another lightness, opaque.
ResolvedColor MutedColor(const ResolvedColor& color, float saturation, float lightness);

// tvOS's RegularBase, and the default Highlights it and the Dock's step on Apple TV write (404 bytes; RegularBaseTv.cpp).
void RegularBaseTV(Spec& spec, const ParametersContext& context, Seams& seams);
void HighlightsDefaultTV(std::uint8_t* highlights, bool dark);

void LayerOpacityFactors(std::uint8_t* parameters);
void BlurLimitByRefraction(float* blur, const std::uint8_t* refraction);
void SetShadow(std::uint8_t* parameters, const std::uint8_t* shadow);
void SetBlur(std::uint8_t* parameters, const std::uint8_t* blur);
void SetEdgeBleed(std::uint8_t* parameters, const std::uint8_t* edgeBleed);
void SetLensing(std::uint8_t* parameters, std::size_t at, const std::uint8_t* lensing);
void SetDarkSpecular(std::uint8_t* parameters, const std::uint64_t* darkSpecular);

} // namespace Glassier::Material::Recipe
