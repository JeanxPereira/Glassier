// The identity glass (26B131): the IdentityRecipe modifier (DesignLibrary sub_195F12AB4), the context's highlights and
// dark specular it is built from, and the style flag of the identity option. Notes: DesignLibrary\GlassIdentity26B131.md.
#include "RegularRecipeInternal.h"

#include "Material/Recipe/Defaults.h"
#include <Glassier/Material/GlassRecipe.h>
#include "Material/Recipe/IdentityRecipe.h"

#include <bit>

namespace Glassier::Material::Recipe {

// HighlightsDefault for the context into a Spec.Highlights (404 bytes), then the Parameters.Highlights: +0 the white
// (spec +8), +8 the inset (+0), +16 the key height at the scale (+24), +24 the key opacity (+12), +32 the spread at the
// scale (+312), +40 the curvature (+384), +48 the amount (+376), +56 the key YCC (+148, 69 bytes), +128 the key offset
// (+296), +136 the fill height at the scale (+88), +144 the fill opacity (+16), +152 the spread again, +160 and +168 the
// curvature and amount again, +176 the fill YCC (+220), +248 the fill offset (+304), +256 the diffuse scales (+392..+403),
// +268 0. The scale is the Environment's dimensions: 48 when nil, else the largest, or where that is nil the minimum
// (48 when nil).
//@re D DesignLibrary sub_195EDA480
void IdentityHighlights(const ParametersContext& context, std::uint8_t* highlights, Seams& seams) {
    alignas(8) std::uint8_t spec[408] = {};
    HighlightsDefault(context, spec, seams);
    const std::uint8_t* dimensions = context.Bytes + EnvironmentDimensions;
    double scale;
    if (dimensions[25] == 1) {
        scale = 48.0;
    } else {
        const double minimum = dimensions[8] == 1 ? 48.0 : Load<double>(dimensions, 0);
        scale = dimensions[24] == 1 ? minimum : Load<double>(dimensions, 16);
    }
    const double angle = AngleValueEvaluate(spec + 312, scale);
    const double keyHeight = ValueEvaluate(spec + 24, scale);
    const double fillHeight = ValueEvaluate(spec + 88, scale);
    std::memset(highlights, 0, 269);
    Store<std::uint32_t>(highlights, 0, Load<std::uint32_t>(spec, 8));
    Store<std::uint64_t>(highlights, 8, Load<std::uint64_t>(spec, 0));
    Store<double>(highlights, 16, keyHeight);
    Store<std::uint32_t>(highlights, 24, Load<std::uint32_t>(spec, 12));
    Store<double>(highlights, 32, angle);
    Store<std::uint64_t>(highlights, 40, Load<std::uint64_t>(spec, 384));
    Store<std::uint64_t>(highlights, 48, Load<std::uint64_t>(spec, 376));
    std::memcpy(highlights + 56, spec + 148, 69);
    Store<std::uint64_t>(highlights, 128, Load<std::uint64_t>(spec, 296));
    Store<double>(highlights, 136, fillHeight);
    Store<std::uint32_t>(highlights, 144, Load<std::uint32_t>(spec, 16));
    Store<double>(highlights, 152, angle);
    Store<std::uint64_t>(highlights, 160, Load<std::uint64_t>(spec, 384));
    Store<std::uint64_t>(highlights, 168, Load<std::uint64_t>(spec, 376));
    std::memcpy(highlights + 176, spec + 220, 69);
    Store<std::uint64_t>(highlights, 248, Load<std::uint64_t>(spec, 304));
    Store<std::uint64_t>(highlights, 256, Load<std::uint64_t>(spec, 392));
    Store<std::uint32_t>(highlights, 264, Load<std::uint32_t>(spec, 400));
    highlights[268] = 0;
}

// The light angle: 0 for the idiom 4; otherwise -pi/4 when the features object's state is 0, or (no object, or state 2)
// the Defaults' +156 bit 0 is clear; else 0. With the pixel length v: a = v >= 0.5 ? -v : -1.6 v, b = v >= 0.5 ? -0.25 :
// -0.3; the dark specular is (-a, Angle(pi/2 + the light angle), 1.309, 1.309, 0.4, a, b).
//@re D DesignLibrary sub_195EDA740
void IdentityDarkSpecular(const ParametersContext& context, std::uint8_t* darkSpecular) {
    const double pixel = Load<double>(context.Bytes, EnvironmentPixelLength);
    double light = 0.0;
    if (context.Bytes[EnvironmentIdiom] != 4) {
        const void* features = Load<const void*>(context.Bytes, EnvironmentFeatures);
        bool askDefaults = features == nullptr;
        if (features != nullptr) {
            const std::uint8_t state = Load<std::uint8_t>(features, 16);
            if (state == 0) light = -0.7853981633974483;
            askDefaults = state == 2;
        }
        if (askDefaults && (SharedDefaultsSettings().Byte12 & 1) == 0) light = -0.7853981633974483;
    }
    const double a = pixel >= 0.5 ? -pixel : pixel * -1.6;
    const double b = pixel >= 0.5 ? -0.25 : -0.3;
    const double angle = AngleWithAnimatableData(AngleAnimatableData(1.5707963267948966) + AngleAnimatableData(light));
    Store<double>(darkSpecular, 0, -a);
    Store<double>(darkSpecular, 8, angle);
    Store<std::uint64_t>(darkSpecular, 16, 0x3FF4F1A6C638D03Full);
    Store<std::uint64_t>(darkSpecular, 24, 0x3FF4F1A6C638D03Full);
    Store<std::uint64_t>(darkSpecular, 32, 0x3FD999999999999Aull);
    Store<double>(darkSpecular, 40, a);
    Store<double>(darkSpecular, 48, b);
}

// The modifier builds every section from constants and the context, each optional one nil when it equals its zero:
// scale (the input's with keep, else 1), update rate 0, platter opacity 1, content opacity 0 for contentHidden (context
// flags 0x8000000) else 1; the shadow (0, 8, the floats +60 and +64 1, colours nil); the blur (+20 1, +24 0.2, +28 0.2,
// +32 0.4); refraction nil; the face (black 0, white 1, saturation 1, the scheme's colour sRGB (1, 1, 1, 0) light or
// zero dark, +76 and +80 1, against the default face effects); the edge bleed (+40 and +44 1, +64 and +84 bytes, the
// u16 +104 by the scheme); the tinting (0, -1, 0, 10); the context's highlights with the key and fill opacities 0 (and the HDR 1
// for context flags 0x8000); the blur fill nil; the ring shadow (+16 1, +32 1); the context's dark specular; the SDR
// adjustment (1.2, 0, 1, 0); the content lensing (16, 0, -3.3, 6.6, 0, 0, pi/2) and the backdrop lensing (the same with
// +40, +44 1); every other section nil. Then DisableUncessaryLayers when the context's options have bit 2.
//@re D DesignLibrary sub_195F12AB4
void IdentityRecipeModifier(Parameters& parameters, const ParametersContext& context, bool keep, Seams& seams) {
    const std::uint8_t* c = context.Bytes;
    const bool dark = c[EnvironmentColorScheme] == 1;
    const ResolvedColor scheme = dark ? ResolvedSRGB(0.0f, 0.0f, 0.0f, 0.0f) : ResolvedSRGB(1.0f, 1.0f, 1.0f, 0.0f);
    const std::uint16_t edgeWord = dark ? 1 : 257;

    alignas(8) std::uint8_t highlightsOfContext[272] = {};
    IdentityHighlights(context, highlightsOfContext, seams);
    alignas(8) std::uint8_t darkSpecularOfContext[56] = {};
    IdentityDarkSpecular(context, darkSpecularOfContext);

    const std::uint64_t flags = Load<std::uint64_t>(c, ContextFlags);
    const float hdr = (flags & 0x8000) != 0 ? 1.0f : Load<float>(highlightsOfContext, 0);
    const float scale = keep ? Load<float>(parameters.Bytes, 0) : 1.0f;
    const float contentOpacity = (flags & 0x8000000) != 0 ? 0.0f : 1.0f;

    Parameters built{};
    std::uint8_t* p = built.Bytes;
    Store<float>(p, 0, scale);
    Store<double>(p, 8, 0.0);
    Store<float>(p, ParametersPlatterOpacity, 1.0f);
    Store<float>(p, ParametersContentOpacity, contentOpacity);

    // The shadow: the candidate against the zero shadow; nil when they are equal.
    {
        alignas(8) std::uint8_t candidate[152] = {};
        Store<double>(candidate, 0, 0.0);
        Store<std::uint64_t>(candidate, 8, 0x4020000000000000ull);
        Store<float>(candidate, 60, 1.0f);
        Store<float>(candidate, 64, 1.0f);
        candidate[84] = 1;
        candidate[104] = 1;
        candidate[124] = 1;
        ShadowPresent(candidate);
        alignas(8) std::uint8_t zero[152] = {};
        zero[84] = 1;
        zero[104] = 1;
        zero[124] = 1;
        ShadowPresent(zero);
        alignas(8) std::uint8_t nil[152] = {};
        ShadowNil(nil);
        const std::uint32_t candidateCase = OptionalShadowCase(candidate);
        const std::uint32_t zeroCase = OptionalShadowCase(zero);
        bool useNil;
        if (candidateCase != 1) {
            useNil = zeroCase != 1 && ShadowEqual(candidate, zero);
        } else {
            useNil = zeroCase == 1;
        }
        std::memcpy(p + ParametersShadow, useNil ? nil : candidate, 145);
    }

    // The blur.
    {
        alignas(8) std::uint8_t candidate[40] = {};
        Store<float>(candidate, 20, 1.0f);
        Store<std::uint32_t>(candidate, 24, 0x3E4CCCCDu);
        Store<std::uint32_t>(candidate, 28, 0x3E4CCCCDu);
        Store<std::uint32_t>(candidate, 32, 0x3ECCCCCDu);
        alignas(8) std::uint8_t zero[40] = {};
        const bool isZero = BlurEqual(candidate, zero);
        std::uint8_t* blur = p + ParametersBlur;
        if (!isZero) std::memcpy(blur, candidate, 40);
        blur[40] = isZero ? 1 : 0;
    }

    // The refraction: nil.
    p[ParametersRefraction + 52] = 1;

    // The face: its YCC against the default face effects'.
    {
        const std::uint8_t* defaults = DefaultFaceEffects();
        std::uint64_t white = 0x3F8000003F800000ull;
        std::uint64_t whiteNil = 0x100000000ull;
        float tail = 1.0f;
        bool faceNil = false;
        bool thirdNil = true;
        ResolvedColor colour = scheme;
        if (Load<float>(defaults, 0) == 0.0f) {
            alignas(8) std::uint8_t ycc[72] = {};
            Store<float>(ycc, 0, 0.0f);
            Store<float>(ycc, 4, 1.0f);
            Store<float>(ycc, 8, 1.0f);
            Store<ResolvedColor>(ycc, 12, scheme);
            ycc[48] = 1;
            ycc[68] = 1;
            if (YCCEqual(ycc, defaults + 4) && Load<float>(defaults, 76) == 1.0f) {
                faceNil = Load<float>(defaults, 80) == 1.0f;
                thirdNil = !faceNil;
                if (faceNil) {
                    tail = 0.0f;
                    white = 0;
                    colour = ResolvedColor{0.0f, 0.0f, 0.0f, 0.0f};
                    whiteNil = 0;
                }
            }
        }
        std::uint8_t* face = p + ParametersFace;
        Store<std::uint64_t>(face, 0, 0);
        Store<std::uint64_t>(face, 8, white);
        Store<ResolvedColor>(face, 16, colour);
        Store<std::uint64_t>(face, 48, whiteNil);
        face[72] = thirdNil ? 1 : 0;
        Store<float>(face, 76, tail);
        Store<float>(face, 80, tail);
        face[84] = faceNil ? 1 : 0;
    }

    // The edge bleed: its YCC against the zero YCC.
    {
        alignas(8) std::uint8_t ycc[72] = {};
        Store<float>(ycc, 4, 1.0f);
        Store<float>(ycc, 8, 1.0f);
        ycc[28] = 1;
        ycc[48] = 1;
        ycc[68] = 1;
        alignas(8) std::uint8_t zero[72] = {};
        zero[28] = 1;
        zero[48] = 1;
        zero[68] = 1;
        std::uint16_t word = edgeWord;
        std::uint64_t pair = 0x3F8000003F800000ull;
        std::uint64_t first = 1;
        std::uint64_t second = 0x100000000ull;
        if (YCCEqual(ycc, zero)) {
            word = dark ? 512 : 257;
            pair = dark ? 0 : 0x3F8000003F800000ull;
            first = dark ? 0 : 1;
            second = dark ? 0 : 0x100000000ull;
        }
        std::uint8_t* bleed = p + ParametersEdgeBleed;
        Store<std::uint64_t>(bleed, 40, pair);
        Store<std::uint64_t>(bleed, 64, first);
        Store<std::uint64_t>(bleed, 80, second);
        Store<std::uint16_t>(bleed, 104, word);
    }

    // The tinting (xmmword_195FACB20), present.
    Store<float>(p, ParametersTinting + 0, 0.0f);
    Store<float>(p, ParametersTinting + 4, -1.0f);
    Store<float>(p, ParametersTinting + 8, 0.0f);
    Store<float>(p, ParametersTinting + 12, 10.0f);
    p[ParametersTinting + 16] = 0;

    // The highlights: the context's with the HDR and a key opacity of 0, against the zero highlights.
    {
        alignas(8) std::uint8_t candidate[272] = {};
        std::memcpy(candidate, highlightsOfContext, 269);
        Store<float>(candidate, 0, hdr);
        Store<float>(candidate, 24, 0.0f);
        // +140 is stored as a u64 of the context's u32 (zero-extended): the fill opacity +144 becomes 0.
        Store<std::uint32_t>(candidate, 144, 0);
        alignas(8) std::uint8_t zero[272] = {};
        zero[84] = 1;
        zero[104] = 1;
        zero[124] = 1;
        zero[204] = 1;
        zero[224] = 1;
        zero[244] = 1;
        alignas(8) std::uint8_t nil[272] = {};
        HighlightsNil(nil);
        const std::uint32_t candidateCase = OptionalHighlightsCase(candidate);
        const std::uint32_t zeroCase = OptionalHighlightsCase(zero);
        bool useNil;
        if (candidateCase != 1) {
            useNil = zeroCase != 1 && HighlightsEqual(candidate, zero);
        } else {
            useNil = zeroCase == 1;
        }
        std::memcpy(p + ParametersHighlights, useNil ? nil : candidate, 269);
    }

    // The blur fill: nil. The ring shadow: +16 1.0, +32 1.0, present.
    p[ParametersBlurFill + 16] = 1;
    Store<double>(p, ParametersRingShadow + 16, 1.0);
    Store<double>(p, ParametersRingShadow + 32, 1.0);
    p[ParametersRingShadow + 40] = 0;

    // The intelligence and the background aberration lensing: nil. The SDR adjustment (xmmword_195FACB30), present.
    p[ParametersIntelligence + 32] = 1;
    p[ParametersBackgroundAberrationLensing + 48] = 1;
    Store<std::uint32_t>(p, ParametersSDRAdjustment + 0, 0x3F99999Au);
    Store<float>(p, ParametersSDRAdjustment + 8, 1.0f);
    p[ParametersSDRAdjustment + 32] = 0;

    // The content and backdrop lensing (ymmword_195FACB40, the backdrop's with xmmword_195FA5A80), each against zero.
    for (const std::size_t at : {ParametersContentLensing, ParametersBackdropLensing}) {
        alignas(8) std::uint8_t candidate[48] = {};
        Store<float>(candidate, 0, 16.0f);
        Store<std::uint32_t>(candidate, 8, 0xC0533333u);
        Store<std::uint32_t>(candidate, 12, 0x40D33333u);
        Store<std::uint64_t>(candidate, 24, 0x3FF921FB54442D18ull);
        if (at == ParametersBackdropLensing) {
            Store<float>(candidate, 40, 1.0f);
            Store<float>(candidate, 44, 1.0f);
        }
        alignas(8) std::uint8_t zero[48] = {};
        const bool isZero = LensingEqual(candidate, zero);
        if (!isZero) std::memcpy(p + at, candidate, 48);
        p[at + 48] = isZero ? 1 : 0;
    }

    // The dark specular: nil when it equals (0, 0, 0, 0, 1, 0, 0); its +0 and +40 are stored 0.
    {
        alignas(8) std::uint8_t candidate[56] = {};
        std::memcpy(candidate, darkSpecularOfContext, 56);
        Store<double>(candidate, 0, 0.0);
        Store<double>(candidate, 40, 0.0);
        alignas(8) std::uint8_t neutral[56] = {};
        Store<double>(neutral, 32, 1.0);
        const bool isNeutral = DarkSpecularEqual(candidate, neutral);
        if (!isNeutral) std::memcpy(p + ParametersDarkSpecular, candidate, 56);
        p[ParametersDarkSpecular + 56] = isNeutral ? 1 : 0;
    }

    // The other sections: nil.
    p[ParametersControlContentLensing + 24] = 1;
    p[ParametersControlDisplacement + 24] = 1;
    p[ParametersContrastEdge + 16] = 1;
    p[ParametersInnerGlow + 16] = 1;
    p[ParametersRadiosity + 32] = 1;
    SiriWaveNil(p + ParametersSiriWave);
    DimensionalityNil(p + ParametersDimensionalityHighlights);
    p[ParametersContourGradient + 52] = 1;

    if ((Load<std::uint64_t>(c, ContextOptions) & 4) != 0) {
        DisableUncessaryLayers(built, context, seams);
    }
    std::memcpy(parameters.Bytes, p, ParametersSize);
}

// resolveLayers (0x195f471a4..0x195f4723c): forced = the options hold forceColorResolution; a glass whose base is not 1
// and not a mix gets style flag 8 when its options hold identity and it is not forced.
//@re D DesignLibrary DesignLibrary.GlassMaterialProvider.resolveLayers
std::uint32_t GlassIdentityStyleFlag(const GlassConfiguration& configuration) {
    const bool forced = (configuration.Options & GlassOptionForceColorResolution) == GlassOptionForceColorResolution;
    const bool identity = (configuration.Options & GlassOptionIdentity) == GlassOptionIdentity;
    return identity && !forced ? 8u : 0u;
}

} // namespace Glassier::Material::Recipe
