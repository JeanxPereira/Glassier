// The glass between two glasses (26B131): SwiftUICore's colour space mix (Color.MixProvider's arithmetic), the default
// Parameters, GlassCompositeParameters' weighted branch and the materialize's glass at a progress.
// Notes: SwiftUICore\ColorMix26B131.md, DesignLibrary\ParametersAnimatable26B131.md, GlassMaterialAnimation26B131.md.
#include "RecipeInternal.h"

#include <Glassier/Material/GlassMix.h>
#include "Material/Recipe/IdentityRecipe.h"
#include <Glassier/Material/RegularRecipe.h>

#include <algorithm>
#include <cmath>

namespace Glassier::Material::Recipe {

namespace {

//@own: the sign-kept sRGB encoding convertIn applies per channel for the device space (1.0 kept as 1.0)
float EncodeDevice(float value) {
    const float magnitude = value > 0.0f ? value : -value;
    float encoded;
    if (magnitude <= 0.0031308f) {
        encoded = magnitude * 12.92f;
    } else {
        encoded = 1.0f;
        if (magnitude != 1.0f) encoded = LibmPowF(magnitude, 0.41666666f) * 1.055f + -0.055f;
    }
    return value > 0.0f ? encoded : -encoded;
}

//@own: the sign-kept sRGB decoding convertOut applies per channel for the device space (1.0 kept as 1.0)
float DecodeDevice(float value) {
    const float magnitude = value <= 0.0f ? -value : value;
    float decoded;
    if (magnitude <= 0.04045f) {
        decoded = magnitude * 0.07739938f;
    } else {
        decoded = 1.0f;
        if (magnitude != 1.0f) decoded = LibmPowF(magnitude * 0.94786733f + 0.052132703f, 2.4f);
    }
    return value > 0.0f ? decoded : -decoded;
}

//@own: the sign-kept cube root convertIn takes of an LMS channel (powf of the magnitude, the sign bit put back)
float SignedCubeRoot(float value) {
    return std::copysign(LibmPowF(std::fabs(value), 0.33333334f), value);
}

} // namespace

// Space 0: the sign-kept sRGB encoding per channel; 1: unchanged; 2: the OKLab LMS rows and a sign-kept cube root. Then
// the three channels times the opacity (premultiplied).
//@re D SwiftUICore _$s7SwiftUI16ResolvedGradientV10ColorSpaceO9convertInyAE014InterpolatableE0VAA0E0V0C0VF
ResolvedColor ColorSpaceConvertIn(std::uint8_t space, const ResolvedColor& color) {
    float r = color.Red, g = color.Green, b = color.Blue;
    if (space == 0) {
        r = EncodeDevice(r);
        g = EncodeDevice(g);
        b = EncodeDevice(b);
    } else if (space != 1) {
        const float l = (color.Red * 0.41222146f + color.Green * 0.53633255f) + color.Blue * 0.051445995f;
        const float m = (color.Red * 0.2119035f + color.Green * 0.6806995f) + color.Blue * 0.10739696f;
        const float s = (color.Red * 0.08830246f + color.Green * 0.28171885f) + color.Blue * 0.6299787f;
        r = SignedCubeRoot(l);
        g = SignedCubeRoot(m);
        b = SignedCubeRoot(s);
    }
    return {color.Opacity * r, color.Opacity * g, color.Opacity * b, color.Opacity};
}

// The channels divided by the opacity when it is not 0 (times 1 / a); space 0 decodes, 2 cubes and applies the inverse
// rows.
//@re D SwiftUICore _$s7SwiftUI16ResolvedGradientV10ColorSpaceO10convertOutyAA0E0V0C0VAE014InterpolatableE0VF
ResolvedColor ColorSpaceConvertOut(std::uint8_t space, const ResolvedColor& components) {
    float r = components.Red, g = components.Green, b = components.Blue;
    const float a = components.Opacity;
    if (a != 0.0f) {
        const float inverse = 1.0f / a;
        r = r * inverse;
        g = g * inverse;
        b = b * inverse;
    }
    if (space == 0) {
        r = DecodeDevice(r);
        g = DecodeDevice(g);
        b = DecodeDevice(b);
    } else if (space != 1) {
        const float l = r * (r * r);
        const float m = g * (g * g);
        const float s = b * (b * b);
        r = (l * 4.0767417f + m * -3.3077116f) + s * 0.23096994f;
        g = (m * 2.6097574f + l * -1.268438f) + s * -0.34131938f;
        b = (l * -0.0041960864f + m * -0.7034186f) + s * 1.7076147f;
    }
    return {r, g, b, a};
}

// convertIn of both, (1 - t) * a + t * b per component, convertOut.
//@re D SwiftUICore _$s7SwiftUI16ResolvedGradientV10ColorSpaceO3mix__2byAA0E0V0C0VAK_AKSftF
ResolvedColor ColorSpaceMix(std::uint8_t space, const ResolvedColor& a, const ResolvedColor& b, float t) {
    const ResolvedColor from = ColorSpaceConvertIn(space, a);
    const ResolvedColor to = ColorSpaceConvertIn(space, b);
    const float s = 1.0f - t;
    const ResolvedColor mixed{s * from.Red + t * to.Red, s * from.Green + t * to.Green, s * from.Blue + t * to.Blue,
                              s * from.Opacity + t * to.Opacity};
    return ColorSpaceConvertOut(space, mixed);
}

// The provider resolves its two colours and mixes them in its space by its fraction: the materialize's is (clear, tint),
// space 2.
//@re D SwiftUICore _$s7SwiftUI5ColorV11MixProviderVAA0cE0A2aFP7resolve2inAC8ResolvedVAA17EnvironmentValuesV_tFTW
ResolvedColor MaterializeTint(const ResolvedColor& tint, float fraction) {
    return ColorSpaceMix(2, ResolvedColor{0.0f, 0.0f, 0.0f, 0.0f}, tint, fraction);
}

// Every section nil or zero: scale, update rate, platter and content opacity 0; the shadow and highlights nil, the edge
// bleed's word +104 512, the Siri wave and dimensionality highlights their nil values, the other sections zero with
// their nil bytes set.
//@re D DesignLibrary sub_195ED1B80
const Parameters& DefaultParameters() {
    static const Parameters parameters = [] {
        Parameters built{};
        std::uint8_t* p = built.Bytes;
        ShadowNil(p + ParametersShadow);
        p[ParametersBlur + 40] = 1;
        p[ParametersRefraction + 52] = 1;
        p[ParametersFace + 84] = 1;
        Store<std::uint16_t>(p, ParametersEdgeBleed + 104, 512);
        p[ParametersTinting + 16] = 1;
        HighlightsNil(p + ParametersHighlights);
        p[ParametersBlurFill + 16] = 1;
        p[ParametersRingShadow + 40] = 1;
        p[ParametersDarkSpecular + 56] = 1;
        p[ParametersIntelligence + 32] = 1;
        p[ParametersBackgroundAberrationLensing + 48] = 1;
        p[ParametersSDRAdjustment + 32] = 1;
        p[ParametersContentLensing + 48] = 1;
        p[ParametersBackdropLensing + 48] = 1;
        p[ParametersControlContentLensing + 24] = 1;
        p[ParametersControlDisplacement + 24] = 1;
        p[ParametersContrastEdge + 16] = 1;
        p[ParametersInnerGlow + 16] = 1;
        p[ParametersRadiosity + 32] = 1;
        SiriWaveNil(p + ParametersSiriWave);
        DimensionalityNil(p + ParametersDimensionalityHighlights);
        p[ParametersContourGradient + 52] = 1;
        return built;
    }();
    return parameters;
}

// The sum starts as AnimatableData.zero; per key, the getter, scale(by: weight) and +=; after the loop the setter on the
// copy of the default Parameters; then the refraction normalization.
//@re D DesignLibrary sub_195F571E0
void GlassCompositeWeightedParameters(std::span<const Parameters> keys, std::span<const double> weights, Parameters& result,
                                      Seams& seams) {
    ParametersAnimatable sum{};
    AnimatableDataZero(sum);
    for (std::size_t i = 0; i < keys.size() && i < weights.size(); ++i) {
        ParametersAnimatable data{};
        ParametersAnimatableData(keys[i], data);
        AnimatableDataScale(data, weights[i]);
        AnimatableDataAddAssign(sum, data);
    }
    result = DefaultParameters();
    ParametersSetAnimatableData(result, sum, seams);
}

//@re D DesignLibrary sub_195ED6C3C
void GlassMixParameters(const Parameters& from, const Parameters& to, double fraction, Parameters& result, Seams& seams) {
    if (fraction <= 0.0 || fraction >= 1.0) {
        result = fraction <= 0.0 ? from : to;
        return;
    }
    ParametersAnimatable start, end;
    ParametersAnimatableData(from, start), ParametersAnimatableData(to, end);
    AnimatableDataScale(start, 1.0 - fraction), AnimatableDataScale(end, fraction);
    AnimatableDataAddAssign(start, end);
    result = from;
    ParametersSetAnimatableData(result, start, seams);
    Store<double>(result.Bytes, 8, std::max(Load<double>(from.Bytes, 8), Load<double>(to.Bytes, 8)));
}

} // namespace Glassier::Material::Recipe
