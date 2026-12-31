#pragma once

#include <Glassier/Material/GlassRecipe.h>

#include <cstddef>
#include <cstdint>
#include <span>

// The glass between two glasses (26B131), as a stock materialize draws it: the material's composite {G2: 1 - p, G: p}
// of the identity glass G2 and the glass G (Notes: DesignLibrary\GlassMaterialAnimation26B131.md), whose Parameters
// GlassCompositeParameters' weighted branch makes by summing each key's Parameters.animatableData scaled by its weight
// and setting the sum into the default Parameters (ParametersAnimatable26B131.md); and the tint mixed from clear
// (Color.MixProvider, SwiftUICore\ColorMix26B131.md).
namespace Glassier::Material::Recipe {

// ResolvedGradient.ColorSpace (raw 0 device, 1 linear, 2 perceptual): the interpolatable components of a Color.Resolved
// (premultiplied), their inverse, and the mix of two colours (SwiftUICore 0x1908487ec, 0x190848b20, 0x190848714).
ResolvedColor ColorSpaceConvertIn(std::uint8_t space, const ResolvedColor& color);
ResolvedColor ColorSpaceConvertOut(std::uint8_t space, const ResolvedColor& components);
ResolvedColor ColorSpaceMix(std::uint8_t space, const ResolvedColor& a, const ResolvedColor& b, float t);

// Color.MixProvider.resolve(in:) (0x1911c191c) of the materialize's tint: (clear, tint) in the perceptual space at the
// fraction.
ResolvedColor MaterializeTint(const ResolvedColor& tint, float fraction);

// GlassMaterialProvider.Parameters.AnimatableData: 2285 bytes in Apple's layout.
inline constexpr std::size_t AnimatableDataSize = 2285;
struct ParametersAnimatable {
    alignas(8) std::uint8_t Bytes[2288];
};

// The default Parameters (sub_195ED1B80, once over dword_1EDA45928): every section nil or zero.
const Parameters& DefaultParameters();

// Parameters.animatableData getter (0x195ec165c), AnimatableData.zero (0x195ec12c8), scale(by:) (0x195ec0258), += (the
// AdditiveArithmetic witness, 0x195eceb60), and the setter (0x195ec2d68).
void ParametersAnimatableData(const Parameters& parameters, ParametersAnimatable& data);
void AnimatableDataZero(ParametersAnimatable& data);
void AnimatableDataScale(ParametersAnimatable& data, double factor);
void AnimatableDataAddAssign(ParametersAnimatable& sum, const ParametersAnimatable& other);
void ParametersSetAnimatableData(Parameters& parameters, const ParametersAnimatable& data, Seams& seams);

// GlassCompositeParameters' weighted branch (sub_195F571E0, 0x195f57598..0x195f584b4): the keys' Parameters (each already
// its recipe's, with the identity modifier for a key of flag 0x200, and its platter opacity) summed by weight onto
// AnimatableData.zero and set into the default Parameters. The refraction normalization and the rest of the composite
// follow in the caller (GlassCompositeParameters' one-key tail).
void GlassCompositeWeightedParameters(std::span<const Parameters> keys, std::span<const double> weights, Parameters& result,
                                      Seams& seams);

// The glass of a materialize at progress p (0 the start glass G2 = `glass` with identity and forceColorResolution, 1 the
// glass): the composite {G2: 1 - p, G: p}, its layers drawn by the composer from the mixed Parameters, the tint (when the
// glass has one) mixed from clear at p. The layers and flags are both keys' (ORed); the colour scheme the glass's.
ResolvedGlass ResolveGlassMixed(const GlassConfiguration& glass, double progress);

// _MixRecipe's Parameters (0x195ee1f88, sub_195ED6C3C): `from` at 0 or less, `to` at 1 or more, else `from` with the animatable data of
// from + (to - from) x fraction, at the higher of the two update rates.
void GlassMixParameters(const Parameters& from, const Parameters& to, double fraction, Parameters& result, Seams& seams);

// _Glass.identity.mix(with: glass, by: fraction), an app's own mix: the glass comes out of no glass at all, its blur, refraction, edges and
// shadow growing together, where an opacity would show the whole glass faintly. Not the materialize's: the start is IdentityRecipe itself
// (its backdrop at full scale), and the two are one recipe under one key. The tint is the glass's own: the mixed one is computed and
// dropped (0x190e830e0). The flags and layers are the glass's; what the identity's side adds to them is not read.
ResolvedGlass ResolveGlassMix(const GlassConfiguration& glass, double fraction);

// An adaptive glass between its two colour schemes (AdaptiveGlass26B131.md, third pass): the composite {the other scheme: 1 - p, the
// glass's: p}, each key's Parameters its own scheme's recipe's, summed as above; the scheme the rest is composed under is the other one
// until p reaches 0.5 (the signed weight sum's sign), the glass's from there.
ResolvedGlass ResolveGlassAdapting(const GlassConfiguration& glass, double progress);

// The glass between its interaction states idle (0) and rollover (1), as Apple TV's focus comes to it.
ResolvedGlass ResolveGlassRollover(const GlassConfiguration& glass, double progress);

// One of the subvariants a Siri glass shows while it changes from one to another, and its weight in the composite.
struct GlassSubvariantWeight {
    std::uint16_t Subvariant = 0;
    double Weight = 0.0;
    bool operator==(const GlassSubvariantWeight&) const = default;
};
// A Siri glass between its subvariants (ThinkingWaveGlassView's __siriSubvariantName, CampoUIInternal sub_263F544D8): the composite of a key
// for each at its weight, every key's Parameters its own subvariant's recipe's. The last is the one it goes to; the weights sum to 1.
ResolvedGlass ResolveGlassSubvariants(const GlassConfiguration& glass, std::span<const GlassSubvariantWeight> subvariants);

} // namespace Glassier::Material::Recipe
