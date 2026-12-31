// The Spec schema of RegularRecipe: the conditions and the witnesses that build the regular glass's
// Spec (RegularBase and its three parts, RegularDiffusionAmount, ApplyAccessibility), 26B131.
#include "RegularRecipeInternal.h"

#include "Material/Recipe/Defaults.h"

#include <bit>
#include <cmath>

namespace Glassier::Material::Recipe {

//@own: libsystem_m's powf, whose result is the correctly rounded one
float PowF(float x, float y) {
    return static_cast<float>(std::pow(static_cast<double>(x), static_cast<double>(y)));
}

namespace {

// The sRGB transfer Color.Resolved.init applies to each component of an .sRGB color.
//@re D SwiftUICore _$s7SwiftUI5ColorV8ResolvedV10colorSpace3red5green4blue7opacityAeC08RGBColorF0O_S4ftcfC
float LinearFromSRGB(float value) {
    const float magnitude = value <= 0.0f ? -value : value;
    float result;
    if (magnitude <= 0.04045f) {
        result = magnitude * std::bit_cast<float>(0x3D9E8391u); // 1 / 12.92
    } else if (magnitude == 1.0f) {
        result = 1.0f;
    } else {
        result = PowF(magnitude * 0.94786733f + 0.052132703f, 2.4f);
    }
    return value > 0.0f ? result : -result;
}

// environment.colorScheme == .dark (ColorScheme's case 1).
//@own: the Equatable comparison of the environment's ColorScheme with .dark, as the steps make it
bool IsDark(const ParametersContext& context) {
    return context.Bytes[EnvironmentColorScheme] == 1;
}

//@own: a Color.Resolved? the way a Spec keeps it: four floats, then the nil byte
void PutColor(std::uint8_t* base, std::size_t at, const ResolvedColor& color, std::uint8_t isNil) {
    Store<ResolvedColor>(base, at, color);
    base[at + 16] = isNil;
}

// Parameters.YCC (69 bytes): black, white, saturation, then three Color.Resolved? (normal, dodge,
// burn fills at 12, 32, 52), each nil (flag 1 at +16) until one is put in.
//@own: the Parameters.YCC the steps write, its three fills nil
void PutYcc(std::uint8_t* ycc, float black, float white, float saturation) {
    Store<float>(ycc, 0, black);
    Store<float>(ycc, 4, white);
    Store<float>(ycc, 8, saturation);
    ycc[12 + 16] = 1;
    ycc[32 + 16] = 1;
    ycc[52 + 16] = 1;
}

// A ParameterScale<CGFloat, Float> (44 bytes): input range (doubles), output range (floats), the
// curve (the sixteen bytes of xmmword_195FA0B90: words 0 and 1) and its two tag bytes (513).
//@own: the ParameterScale<CGFloat, Float> the steps write
void PutScale(std::uint8_t* at, double inputLower, double inputUpper, float outputLower, float outputUpper) {
    Store<double>(at, 0, inputLower);
    Store<double>(at, 8, inputUpper);
    Store<float>(at, 16, outputLower);
    Store<float>(at, 20, outputUpper);
    Store<std::uint64_t>(at, 24, 0x0000000100000000ull);
    Store<std::uint64_t>(at, 32, 0);
    Store<std::uint16_t>(at, 40, 513);
}

// The three ranges of the Intelligence edge (58 bytes each): a pair of doubles, two nil cells and
// a last flag of 1.
//@own: one range of the Intelligence edge the base writes
void PutEdgeRange(std::uint8_t* range, std::uint64_t lower, std::uint64_t upper) {
    Store<std::uint64_t>(range, 0, lower);
    Store<std::uint64_t>(range, 8, upper);
    Store<std::uint64_t>(range, 16, 0);
    range[24] = 1;
    Store<std::uint64_t>(range, 32, 0);
    range[40] = 1;
    range[57] = 1;
}

} // namespace

//@re D SwiftUICore _$s7SwiftUI5ColorV8ResolvedV10colorSpace3red5green4blue7opacityAeC08RGBColorF0O_S4ftcfC
ResolvedColor ResolvedSRGB(float red, float green, float blue, float opacity) {
    return {LinearFromSRGB(red), LinearFromSRGB(green), LinearFromSRGB(blue), opacity};
}

//@re D DesignLibrary sub_195F7F598
ResolvedColor ResolvedColorMix(const ResolvedColor& a, double t, const ResolvedColor& b) {
    const float rest = static_cast<float>(1.0 - t);
    const float part = static_cast<float>(t);
    const float red = Encoded(b.Red) * rest + Encoded(a.Red) * part;
    const float green = Encoded(b.Green) * rest + Encoded(a.Green) * part;
    const float blue = Encoded(b.Blue) * rest + Encoded(a.Blue) * part;
    const float opacity = a.Opacity * part + b.Opacity * rest;
    return ResolvedSRGB(red, green, blue, opacity);
}

// The backdrop scale buckets: off_1E3F14A90 (three, for a pixel above a third of a point) and
// off_1E3F14AC0 (four). A Swift array: isa, refcount, count at +16, capacity word at +24, floats.
//@re D DesignLibrary off_1E3F14A90
const std::uint8_t* BackdropScaleBuckets(bool fine) {
    struct ArrayImage {
        alignas(16) std::uint8_t Bytes[48];
    };
    static const ArrayImage three = [] {
        ArrayImage image{};
        Store<std::uint64_t>(image.Bytes, 16, 3);
        Store<std::uint64_t>(image.Bytes, 24, 6);
        const float values[3] = {0.125f, 0.25f, 0.5f};
        std::memcpy(image.Bytes + 32, values, sizeof values);
        return image;
    }();
    static const ArrayImage four = [] {
        ArrayImage image{};
        Store<std::uint64_t>(image.Bytes, 16, 4);
        Store<std::uint64_t>(image.Bytes, 24, 8);
        const float values[4] = {0.125f, 0.25f, std::bit_cast<float>(0x3EAAAAABu), 0.5f};
        std::memcpy(image.Bytes + 32, values, sizeof values);
        return image;
    }();
    return fine ? four.Bytes : three.Bytes;
}

// A smoothstep over floats: the curve is (from, to, low, high) and two optional cells (float and
// nil byte at 16/20 and 24/28).
//@re D DesignLibrary sub_195ED73F8
float CurveSmoothstepFloat(const std::uint8_t* self, float a2) {
    double v2 = 0.0, v7, v8, v13, v14, v15, v16, v17, v19, v20, v24, v25, v26;
    float v3, v4, v5, v6, v10, v11, v12, v21, v22;
    bool v9, v18;
    v4 = Load<float>(self, 0);
    v3 = Load<float>(self, 4);
    v5 = Load<float>(self, 8);
    v6 = Load<float>(self, 12);
    v7 = std::sqrt(static_cast<double>((v3 - v4) * (v3 - v4)));
    if (v7 <= 0x1p-26) goto Label26;
    v8 = std::sqrt(static_cast<double>((a2 - v4) * (a2 - v4)));
    if (a2 < v4) v8 = -v8;
    v2 = v8 / v7;
    v9 = self[28] == 1 || self[20] == 1;
    if (v9 || v2 <= 1.0) {
        if (v2 < 0.0) {
            v20 = 0.0;
            goto Label24;
        }
        v20 = 1.0;
        if (v2 > 1.0) {
        Label24:
            if (v5 <= v6) {
            Label25:
                v21 = v6 - v5;
                goto Label30;
            }
        Label27:
            if (v6 > v5) __builtin_trap();
            v20 = 1.0 - v20;
            v21 = v5 - v6;
            goto Label29;
        }
    Label26:
        v20 = v2;
        if (v5 <= v6) goto Label25;
        goto Label27;
    }
    v10 = Load<float>(self, 24);
    v11 = v3 + v10;
    if (v3 > v11) __builtin_trap();
    v12 = Load<float>(self, 16);
    v13 = std::sqrt(static_cast<double>((v11 - v3) * (v11 - v3)));
    if (v13 <= 0x1p-26) {
        v16 = 0.0;
        if (v6 >= v5) {
        Label15:
            if (v6 > v12) __builtin_trap();
            v17 = 1.0;
            if (v16 <= 1.0) v17 = v16;
            v18 = v16 < 0.0;
            v19 = 0.0;
            if (!v18) v19 = v17;
            v20 = v19 * v19 * (3.0 - (v19 + v19));
            v21 = v12 - v6;
        Label29:
            v5 = Load<float>(self, 12);
            goto Label30;
        }
    } else {
        v14 = std::sqrt(static_cast<double>((a2 - v3) * (a2 - v3)));
        v15 = a2 >= v3 ? v14 : -v14;
        v16 = v15 / v13;
        if (v6 >= v5) goto Label15;
    }
    if (v12 > v5) __builtin_trap();
    v24 = 1.0;
    v25 = 1.0 - v16;
    if (v25 <= 1.0) v24 = v25;
    v18 = v25 < 0.0;
    v26 = 0.0;
    if (!v18) v26 = v24;
    v20 = v26 * v26 * (3.0 - (v26 + v26));
    v21 = v5 - v12;
    v5 = Load<float>(self, 16);
Label30:
    v22 = static_cast<float>(v20);
    return v5 + v21 * v22;
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_TVCondition_SchemaCondition_method3
bool TVCondition(const ParametersContext& context) {
    return context.Bytes[EnvironmentIdiom] == 4;
}

// `self` is the condition's byte (the recipe builder stores 1).
//@re D DesignLibrary DesignLibrary_GlassRecipes_InactiveCondition_SchemaCondition_method3
bool InactiveCondition(std::uint8_t self, const ParametersContext& context) {
    const std::uint64_t flags = Load<std::uint64_t>(context.Bytes, ContextFlags);
    const bool notActive = (flags & 2) == 0;
    const bool subdued = (flags & 4) != 0;
    const bool chosen = self == 0 ? notActive : subdued;
    return (flags & 2) == 0 ? notActive : chosen;
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_ReducedTransparencyCondition_SchemaCondition_method3
bool ReducedTransparencyCondition(const ParametersContext& context) {
    return (context.Bytes[ContextFlags] & 0x10) != 0;
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_IncreaseContrastCondition_SchemaCondition_method3
bool IncreaseContrastCondition(const ParametersContext& context) {
    return (context.Bytes[ContextFlags] & 8) != 0;
}

// The default Spec.Highlights (404 bytes) for the context. The headroom is the Defaults' float at
// +144 unless its nil byte (+148) is set, then 1.2 (sub_195F41848).
//@re D DesignLibrary sub_195EEF0B0
void HighlightsDefault(const ParametersContext& context, std::uint8_t* spec, Seams& seams) {
    constexpr std::size_t Inset = 0, White = 8, KeyOpacity = 12, FillOpacity = 16, KeyHeight = 24, FillHeight = 88,
                          KeyYcc = 148, FillYcc = 220, KeyOffset = 296, FillOffset = 304, Spread = 312, Amount = 376,
                          Curvature = 384, DiffuseHeightScale = 392, DiffuseSpreadScale = 396, DiffuseAmountScale = 400;
    if (!InactiveDarkSpecularCondition(context)) {
        seams.Hit("HighlightsDefault (sub_195EEF0B0): the ungated looks, dark and light");
        return;
    }
    const DefaultsSettings& settings = SharedDefaultsSettings();
    const float white = settings.Byte4 != 1 ? std::bit_cast<float>(settings.Word0) : std::bit_cast<float>(0x3F99999Au);
    const ResolvedColor dodgeFill = ResolvedSRGB(0.15f, 0.15f, 0.15f, 1.0f);
    const std::uint8_t dodgeFillIsNil = 0;
    const float saturation = 1.0f;
    const float black = std::bit_cast<float>(0x3E000000u);      // 0.125
    const float whitePoint = std::bit_cast<float>(0x3F666666u); // 0.9
    const double spreadInput[2] = {96.0, 192.0};
    const double spreadOutput[2] = {std::bit_cast<double>(0x3FF657184AE74487ull),  // 80 degrees
                                    std::bit_cast<double>(0x3FF921FB54442D18ull)}; // 90 degrees
    const double curvature = 0.75;

    Store<double>(spec, Inset, 0.0);
    Store<float>(spec, White, white);
    Store<float>(spec, KeyOpacity, 1.0f);
    Store<float>(spec, FillOpacity, 1.0f);
    Store<double>(spec, KeyHeight, 1.0);
    spec[KeyHeight + 57] = 0;
    Store<double>(spec, FillHeight, 1.0);
    spec[FillHeight + 57] = 0;
    for (const std::size_t at : {KeyYcc, FillYcc}) {
        std::uint8_t* ycc = spec + at;
        Store<float>(ycc, 0, black);
        Store<float>(ycc, 4, whitePoint);
        Store<float>(ycc, 8, saturation);
        Store<std::uint64_t>(ycc, 12, 0);
        Store<std::uint64_t>(ycc, 20, 0);
        ycc[28] = 1;
        PutColor(ycc, 32, dodgeFill, dodgeFillIsNil);
        Store<std::uint64_t>(ycc, 52, 0);
        Store<std::uint64_t>(ycc, 60, 0);
        ycc[68] = 1;
    }
    Store<std::uint64_t>(spec, KeyOffset, 0);
    Store<std::uint64_t>(spec, FillOffset, 0);
    Store<double>(spec, Spread, spreadInput[0]);
    Store<double>(spec, Spread + 8, spreadInput[1]);
    Store<double>(spec, Spread + 16, spreadOutput[0]);
    Store<double>(spec, Spread + 24, spreadOutput[1]);
    Store<std::uint64_t>(spec, Spread + 32, 0);
    spec[Spread + 40] = 1;
    Store<std::uint64_t>(spec, Spread + 48, 0);
    Store<std::uint16_t>(spec, Spread + 56, 513);
    Store<double>(spec, Amount, 0.5);
    Store<double>(spec, Curvature, curvature);
    Store<float>(spec, DiffuseHeightScale, 0.0f);
    Store<float>(spec, DiffuseSpreadScale, 0.0f);
    Store<float>(spec, DiffuseAmountScale, 0.0f);
}

// RegularBase.<anon>.Base: the Spec of the regular glass, built on the frame and moved over the
// old one. This port has the gated looks (sub_195ED53F0 true), light and dark; the bytes the binary
// leaves to its frame are zero here.
//@re D DesignLibrary DesignLibrary_GlassRecipes_RegularBase_anon_Base_Schema_method5
void RegularBaseAnonBase(Spec& result, const ParametersContext& context, Seams& seams) {
    if (!InactiveDarkSpecularCondition(context)) {
        seams.Hit("RegularBase.<anon>.Base: the ungated looks (GlassBaseDimensions sub_195EDA2A0, the frost)");
        return;
    }
    Spec built{};
    std::uint8_t* spec = built.Bytes;
    const std::uint8_t* c = context.Bytes;
    const bool isDark = IsDark(context);
    const double pixelLength = Load<double>(c, EnvironmentPixelLength);

    // The look, by scheme.
    ResolvedColor faceNormalFill;
    float faceMaxLuminance, faceWhite, faceBlack, faceSaturation;
    float edgeBleedBlack, edgeBleedWhite, edgeBleedSaturation, edgeBleedOpacityUpper;
    float shadowOpacityUpper;
    float blurFillLightenOpacity = 0.0f, blurFillDarkenOpacity = 0.0f;
    if (isDark) {
        faceNormalFill = ResolvedSRGB(0.0f, 0.0f, 0.0f, 0.0f);
        // The environment's Dimensions?: 48 where there is none.
        const std::uint8_t* dimensions = c + EnvironmentDimensions;
        double dimension;
        if (dimensions[25] == 1) {
            dimension = 48.0;
        } else if (dimensions[24] == 1) {
            dimension = Load<double>(dimensions, 0);
            if (dimensions[8] == 1) dimension = 48.0;
        } else {
            dimension = Load<double>(dimensions, 16);
        }
        // xmmword_195FACF70: (64, 104, 0.6, 0.35), then two nil cells.
        alignas(16) std::uint8_t curve[32] = {};
        const float points[4] = {64.0f, 104.0f, std::bit_cast<float>(0x3F19999Au), std::bit_cast<float>(0x3EB33333u)};
        std::memcpy(curve, points, sizeof points);
        curve[20] = 1;
        curve[28] = 1;
        faceMaxLuminance = CurveSmoothstepFloat(curve, static_cast<float>(dimension));
        faceWhite = 1.125f;
        edgeBleedOpacityUpper = 0.8f;
        edgeBleedSaturation = 1.0f;
        edgeBleedWhite = 0.5f;
        edgeBleedBlack = 0.125f;
        shadowOpacityUpper = 0.6f;
        faceSaturation = 1.3f;
        blurFillDarkenOpacity = 0.9f;
        faceBlack = 0.125f;
    } else {
        edgeBleedWhite = 1.0f;
        faceNormalFill = ResolvedSRGB(1.0f, 1.0f, 1.0f, 0.2f);
        edgeBleedOpacityUpper = 0.5f;
        shadowOpacityUpper = 0.4f;
        blurFillLightenOpacity = 0.9f;
        faceWhite = 1.03f;
        faceBlack = 0.4f;
        edgeBleedBlack = 0.9f;
        edgeBleedSaturation = 1.2f;
        faceSaturation = 1.2f;
        faceMaxLuminance = 1.0f;
    }

    HighlightsDefault(context, spec + SpecHighlights, seams);

    // The dark specular follows the pixel.
    const bool belowHalf = pixelLength < 0.5;
    const double darkSpecularColorBias = pixelLength >= 0.5 ? -0.25 : -0.3;
    const double darkSpecularEffectOffset = belowHalf ? pixelLength * -1.6 : -pixelLength;
    const double darkSpecularHeight = -darkSpecularEffectOffset;
    const double darkSpecularSpreadSDR = std::bit_cast<double>(0x3FF4F1A6C638D03Full);

    // The backdrop scale.
    std::uint64_t backdropScaleHead;
    const std::uint8_t* backdropScaleBuckets;
    const std::uint64_t backgroundContent = Load<std::uint64_t>(c, EnvironmentBackgroundContent);
    if ((backgroundContent & 0xFFFFFFFFFFFFFFFDull) != 0) {
        backdropScaleBuckets = nullptr;
        backdropScaleHead = 1048576000;
        blurFillLightenOpacity = 0.0f;
        blurFillDarkenOpacity = 0.0f;
    } else {
        // The Defaults' byte +217 (settings +73).
        const std::uint8_t flag = SharedDefaultsSettings().Byte73;
        if (flag == 2 || (flag & 1) != 0) {
            backdropScaleBuckets = BackdropScaleBuckets(!(pixelLength > std::bit_cast<double>(0x3FD5555555555559ull)));
            backdropScaleHead = 0x400000003D4CCCCDull;
        } else {
            backdropScaleBuckets = nullptr;
            backdropScaleHead = 1048576000;
        }
    }
    Store<std::uint64_t>(spec, 0, backdropScaleHead);
    Store<std::uint64_t>(spec, 8, std::bit_cast<std::uintptr_t>(backdropScaleBuckets));

    // Spec.Shadow (282).
    std::uint8_t* shadow = spec + SpecShadow;
    Store<double>(shadow, 0, 0.0);
    Store<double>(shadow, 8, 0.0);
    Store<double>(shadow, 16, 0.0);
    PutScale(shadow + 24, 64.0, 160.0, 0.04f, shadowOpacityUpper);
    Store<double>(shadow, 72, 64.0);  // xmmword_195FAA4C0: 64 ... 160
    Store<double>(shadow, 80, 160.0);
    Store<double>(shadow, 88, 4.0);   // xmmword_195FACF80: 4 ... 24
    Store<double>(shadow, 96, 24.0);
    shadow[72 + 40] = 1;
    shadow[72 + 56] = 1;
    shadow[72 + 57] = 2;
    Store<double>(shadow, 136, 0.0); // CGSize(0, 8)
    Store<double>(shadow, 144, 8.0);
    PutYcc(shadow + 152, 0.0f, 1.0f, 1.0f);
    PutColor(shadow + 152, 12, ResolvedSRGB(0.0f, 0.0f, 0.0f, 0.3f), 0);
    Store<double>(shadow, 224, 0.0);
    Store<double>(shadow, 232, 160.0);
    Store<double>(shadow, 240, 0.0);
    Store<double>(shadow, 248, 1.0);
    Store<std::uint64_t>(shadow, 256, 0);
    shadow[264] = 1;
    Store<std::uint64_t>(shadow, 272, 0);
    shadow[280] = 1;
    shadow[281] = 0;

    // Spec.Blur (105).
    std::uint8_t* blur = spec + SpecBlur;
    Store<float>(blur, 0, 1.0f);
    const float opacities[4] = {1.0f, 0.5f, 0.5f, 1.0f};
    std::memcpy(blur + 4, opacities, sizeof opacities);
    const float payloads[4] = {0.5f, -1.0f, 0.0f, 0.0f};
    const std::uint8_t cases[4] = {1, 0, 0, 0}; // inset, then fixed
    for (std::size_t i = 0; i < 4; ++i) {
        Store<float>(blur, 20 + 8 * i, payloads[i]);
        blur[20 + 8 * i + 4] = cases[i];
    }
    PutScale(blur + 56, 64.0, 160.0, 0.0f, 4.0f);
    Store<float>(blur, 100, 5.0f);
    blur[104] = 0;

    // Spec.Refraction (100).
    std::uint8_t* refraction = spec + SpecRefraction;
    Store<double>(refraction, 0, 0.25);
    Store<double>(refraction, 8, 0.0);
    Store<double>(refraction, 16, 20.0);
    Store<double>(refraction, 24, -0.5);
    Store<double>(refraction, 32, -60.0); // xmmword_195FAA8E0: -60 ... infinity
    Store<double>(refraction, 40, INFINITY);
    Store<double>(refraction, 48, 0.2);
    Store<double>(refraction, 56, 16.0);
    Store<double>(refraction, 64, INFINITY);
    Store<double>(refraction, 72, 0.25);
    Store<double>(refraction, 80, 16.0);
    Store<double>(refraction, 88, INFINITY);
    Store<float>(refraction, 96, 0.6f);

    // Spec.EdgeBleed (150).
    std::uint8_t* edgeBleed = spec + SpecEdgeBleed;
    PutScale(edgeBleed, 64.0, 160.0, 0.0f, edgeBleedOpacityUpper);
    Store<double>(edgeBleed, 48, 0.35);
    Store<double>(edgeBleed, 56, 0.35);
    Store<double>(edgeBleed, 64, 0.35);
    Store<double>(edgeBleed, 72, 160.0);
    PutYcc(edgeBleed + 80, edgeBleedBlack, edgeBleedWhite, edgeBleedSaturation);
    edgeBleed[149] = isDark ? 0 : 1;

    // Parameters.FaceEffects (84).
    std::uint8_t* face = spec + SpecFaceEffect;
    Store<float>(face, 0, 1.0f);
    PutYcc(face + 4, faceBlack, faceWhite, faceSaturation);
    PutColor(face + 4, 12, faceNormalFill, 0);
    Store<float>(face, 76, faceMaxLuminance);
    Store<float>(face, 80, isDark ? faceMaxLuminance : 0.94f);

    // Spec.Highlights: the three diffuse scales of the gated looks.
    std::uint8_t* highlights = spec + SpecHighlights;
    Store<float>(highlights, 392, 8.0f);
    Store<float>(highlights, 396, 0.65f);
    Store<float>(highlights, 400, 0.15f);

    // Spec.BlurFill (16).
    std::uint8_t* blurFill = spec + SpecBlurFill;
    Store<float>(blurFill, 0, 16.0f);
    Store<float>(blurFill, 4, blurFillLightenOpacity);
    Store<float>(blurFill, 8, blurFillDarkenOpacity);
    Store<float>(blurFill, 12, 0.5f);

    // Spec.RingShadow (40).
    std::uint8_t* ringShadow = spec + SpecRingShadow;
    Store<double>(ringShadow, 0, 8.0);
    Store<double>(ringShadow, 8, 4.0);
    Store<double>(ringShadow, 16, 5.0);
    Store<float>(ringShadow, 24, 0.06f);
    Store<double>(ringShadow, 32, 1.0);

    // Spec.DarkSpecular (48): the spread is the SDR one, except for the light look.
    std::uint8_t* darkSpecular = spec + SpecDarkSpecular;
    Store<double>(darkSpecular, 0, darkSpecularHeight);
    Store<double>(darkSpecular, 8, isDark ? darkSpecularSpreadSDR : std::bit_cast<double>(0x3FFACEE9F37BEBD6ull));
    Store<double>(darkSpecular, 16, isDark ? darkSpecularSpreadSDR : std::bit_cast<double>(0x3FFD99CCFCD8D466ull));
    Store<double>(darkSpecular, 24, 0.4);
    Store<double>(darkSpecular, 32, darkSpecularEffectOffset);
    Store<double>(darkSpecular, 40, darkSpecularColorBias);

    // Spec.Intelligence: one edge.
    std::uint8_t* intelligence = spec + SpecIntelligence;
    Store<float>(intelligence, 0, 4.0f);
    Store<float>(intelligence, 4, 1.0f);
    PutEdgeRange(intelligence + 8, 0x3FB807B08A69BB70ull, 0x3FF9B2E3E95BBDC4ull);
    PutEdgeRange(intelligence + 72, 0x3F9C31FB83AF4253ull, 0x403014817119F3D3ull);
    PutEdgeRange(intelligence + 136, 0xBFD56300F6114D38ull, 0x4029E5BA2716BF9Cull);

    // Spec.Lensing of the background aberration.
    std::uint8_t* aberration = spec + SpecBackgroundAberrationLensing;
    Store<std::uint64_t>(aberration, 0, 0x3FB9F49F49F49F4Aull);
    Store<std::uint64_t>(aberration, 8, 0xBFC38E38E38E38E4ull);
    Store<std::uint64_t>(aberration, 16, 0x3FC8E38E38E38E39ull);
    Store<std::uint64_t>(aberration, 24, 0xBFDAAAAAAAAAAAABull);
    Store<std::uint64_t>(aberration, 56, 0xC004A58419521E64ull);
    Store<float>(aberration, 64, 0.0f);
    Store<float>(aberration, 68, 1.0f);

    // The content lensing: from content effect 2 on.
    if (c[ContextContentEffect] >= 2) {
        std::uint8_t* lensing = spec + SpecContentLensing;
        Store<float>(lensing, 0, 16.0f);
        Store<float>(lensing, 4, -16.0f);
        Store<float>(lensing, 8, -3.3f);
        Store<float>(lensing, 12, 6.6f);
        Store<float>(lensing, 16, -5.0f);
        Store<std::uint64_t>(lensing, 24, 0x3FF921FB54442D18ull);
        Store<float>(lensing, 44, 1.0f);
    }

    // The adaptivity: nil.
    Store<std::uint64_t>(spec, SpecAdaptivity + 24, 0xFF0000000000ull);

    // The SDR adjustment of the gate.
    Store<float>(spec, SpecSDRAdjustment, 1.2f);
    Store<float>(spec, SpecSDRAdjustment + 4, 0.0f);
    Store<float>(spec, SpecSDRAdjustment + 8, 1.0f);
    Store<double>(spec, SpecSDRAdjustment + 16, 0.0);
    Store<double>(spec, SpecSDRAdjustment + 24, 0.0);

    result = built;
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_RegularBase_Adaptivity_Schema_method5
void RegularBaseAdaptivity(Spec& spec, const ParametersContext& context, Seams& seams) {
    if ((context.Bytes[ContextFlags + 3] & 1) != 0) return;
    if (!InactiveDarkSpecularCondition(context)) {
        seams.Hit("RegularBase.Adaptivity: the ungated looks");
        return;
    }
    const bool dark = IsDark(context);
    // The new Adaptivity: 78 bytes.
    alignas(8) std::uint8_t value[96] = {};
    // xmmword_195FA57E0 (dark) and xmmword_195FA57D0 (light).
    static const std::uint8_t darkRow[16] = {0xcd, 0xcc, 0x4c, 0x3d, 0x00, 0x00, 0x80, 0xbf,
                                             0x66, 0x66, 0x66, 0x3f, 0x00, 0x00, 0x80, 0x3f};
    static const std::uint8_t lightRow[16] = {0xcd, 0xcc, 0xcc, 0x3e, 0x00, 0x00, 0x80, 0xbf,
                                              0x0a, 0xd7, 0x83, 0x3f, 0x00, 0x00, 0x80, 0x3f};
    std::memcpy(value + 32, dark ? darkRow : lightRow, 16);
    Store<std::int64_t>(value, 48, 1036831949);
    value[48 + 28] = 0;
    value[48 + 29] = 0;
    Store<std::uint64_t>(value, 0, dark ? 1033476506 : 1045220557);
    std::uint8_t* adaptivity = spec.Bytes + SpecAdaptivity;
    std::memcpy(adaptivity, value, 78);
}

// Flag 0x1000000 (the increased diffusion): the face's tint (676), its two numbers at 680 and 684, and the face
// colour (688..700, nil at 704). Dark with the gate on gets black at 0.6; otherwise only the colour's opacity changes.
//@re D DesignLibrary DesignLibrary_GlassRecipes_RegularBase_anon_IncreasedDiffusion_Schema_method5
void RegularBaseIncreasedDiffusion(Spec& spec, const ParametersContext& context, Seams&) {
    const bool dark = IsDark(context);
    const bool gate = InactiveDarkSpecularCondition(context);
    if ((context.Bytes[ContextFlags + 3] & 1) == 0) return;
    std::uint8_t* s = spec.Bytes;
    float second;
    if (dark) {
        if (gate) {
            PutColor(s, 688, ResolvedSRGB(0.0f, 0.0f, 0.0f, std::bit_cast<float>(0x3F19999Au)), 0);
        } else if (s[704] != 1) {
            Store<std::uint32_t>(s, 700, 0x3F19999Au);
        }
        Store<std::uint32_t>(s, 676, 0x3E4CCCCDu);
        second = 0.75f;
    } else {
        if (s[704] != 1) Store<std::uint32_t>(s, 700, 0x3F4CCCCDu);
        Store<std::uint32_t>(s, 676, 0x3E800000u);
        second = std::bit_cast<float>(0x3F83D70Au);
    }
    Store<float>(s, 680, second);
    Store<std::uint32_t>(s, 684, 0x40000000u);
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_RegularBase_Schema_method5
void RegularBase(Spec& spec, const ParametersContext& context, Seams& seams) {
    if (TVCondition(context)) return RegularBaseTV(spec, context, seams);   // tvOS's own; the Mac's image has only its own numbers for the idiom
    RegularBaseAnonBase(spec, context, seams);
    RegularBaseAdaptivity(spec, context, seams);
    RegularBaseIncreasedDiffusion(spec, context, seams);
}

// The amount a of the Environment's diffusion (field 24) moves the blur fill pair (1168, 1172), its third number (1176)
// and the face colour (688..700): from 0.5 up toward 0.9 (0 where a pair member is not positive), 1 and the target
// colour at opacity 0.5, by t = clamp(2 (a - 0.5)); from 0.5 down toward 0.75 of the pair, 0 and the target at opacity 0,
// by u = clamp(2 a), dark also moving the dark numbers 748 and 752 toward the curve (64, 104, 0.6, 0.45) at the
// dimension. The target is white, or the grey of the face's tint (676) in dark.
//@re D DesignLibrary DesignLibrary_GlassRecipes_RegularDiffusionAmount_Schema_method5
void RegularDiffusionAmount(Spec& spec, const ParametersContext& context, Seams&) {
    if (!InactiveDarkSpecularCondition(context)) return;
    const std::uint8_t* diffusion = context.Bytes + EnvironmentDiffusion;
    if (diffusion[4] == 1) return;
    const float amount = Load<float>(diffusion, 0);
    if (std::fabs(amount + -0.5f) < std::bit_cast<float>(0x39B504F3u)) return;
    const bool dark = IsDark(context);
    std::uint8_t* s = spec.Bytes;
    const float pairX = Load<float>(s, 1168);
    const float pairY = Load<float>(s, 1172);
    // qword_195FAD020 (0, 0.9) and qword_195FAD028 (0.9, 0).
    const float nine = std::bit_cast<float>(0x3F666666u);
    float targetX, targetY;
    if (pairX <= 0.0f) {
        targetX = 0.0f;
        targetY = pairY > 0.0f ? nine : 0.0f;
    } else {
        targetX = nine;
        targetY = pairY <= 0.0f ? 0.0f : nine;
    }
    const float third = Load<float>(s, 1176);
    const bool hasFace = s[704] != 1;
    const ResolvedColor face = Load<ResolvedColor>(s, 688);
    const float grey = Load<float>(s, 676);
    if (amount >= 0.5f || std::isnan(amount)) {
        double t = (static_cast<double>(amount) + -0.5) + (static_cast<double>(amount) + -0.5);
        t = t >= 0.0 ? t : 0.0;
        t = t > 1.0 ? 1.0 : t;
        const float rest = static_cast<float>(1.0 - t);
        const float part = static_cast<float>(t);
        Store<float>(s, 1176, third * rest + part);
        Store<float>(s, 1168, targetX * part + pairX * rest);
        Store<float>(s, 1172, targetY * part + pairY * rest);
        if (!hasFace) return;
        const ResolvedColor target = dark ? ResolvedSRGB(grey, grey, grey, 0.5f) : ResolvedSRGB(1.0f, 1.0f, 1.0f, 0.5f);
        PutColor(s, 688, ResolvedColorMix(target, t, face), 0);
        return;
    }
    double u = static_cast<double>(amount) + static_cast<double>(amount);
    u = u >= 0.0 ? u : 0.0;
    u = u > 1.0 ? 1.0 : u;
    const float rest = static_cast<float>(1.0 - u);
    const float part = static_cast<float>(u);
    Store<float>(s, 1176, rest * 0.0f + third * part);
    Store<float>(s, 1168, pairX * part + (pairX * 0.75f) * rest);
    Store<float>(s, 1172, pairY * part + (pairY * 0.75f) * rest);
    if (hasFace) {
        const ResolvedColor target = dark ? ResolvedSRGB(grey, grey, grey, 0.0f) : ResolvedSRGB(1.0f, 1.0f, 1.0f, 0.0f);
        PutColor(s, 688, ResolvedColorMix(face, u, target), 0);
    }
    if (!dark) return;
    // The Environment's dimensions (field 10, 136): 48 when absent, else the minimum distance, or the second (152) when
    // present.
    const std::uint8_t* dimensions = context.Bytes + EnvironmentDimensions;
    double dimension;
    if (dimensions[25] == 1) {
        dimension = 48.0;
    } else {
        dimension = dimensions[8] == 1 ? 48.0 : Load<double>(dimensions, 0);
        if (dimensions[24] != 1) dimension = Load<double>(dimensions, 16);
    }
    // xmmword_195FACFF0, then the two cells nil.
    alignas(8) std::uint8_t curve[32] = {};
    const float range[4] = {64.0f, 104.0f, std::bit_cast<float>(0x3F19999Au), std::bit_cast<float>(0x3EE66666u)};
    std::memcpy(curve, range, sizeof range);
    curve[20] = 1;
    curve[28] = 1;
    const float value = CurveSmoothstepFloat(curve, static_cast<float>(dimension)) * rest + Load<float>(s, 748) * part;
    Store<float>(s, 748, value);
    Store<float>(s, 752, value);
}

// The increased contrast borders. Under V2Condition the face's opacities (+676, +680), its colour (+688) and +684 are set
// whole, black or white by the scheme, and the stroke widths (+772) with `strong`; under V1Condition the opacities move.
//@re D DesignLibrary sub_195EF731C
void IncreasedContrastBorders(Spec& spec, const ParametersContext& context, bool strong) {
    std::uint8_t* s = spec.Bytes;
    const bool dark = IsDark(context);
    if (InactiveDarkSpecularCondition(context)) {   // sub_195ED53F0, V2Condition
        if (dark) {
            Store<std::uint64_t>(s, 676, strong ? 0x3E4CCCCD3DCCCCCDull : 0x3E99999A3DCCCCCDull);   // qword_195FA9FA8 when strong
            const float grey = std::bit_cast<float>(0x3DF5C28Fu);
            PutColor(s, 688, strong ? ResolvedSRGB(0.0f, 0.0f, 0.0f, std::bit_cast<float>(0x3EE66666u))
                                    : ResolvedSRGB(grey, grey, grey, std::bit_cast<float>(0x3ECCCCCDu)), 0);
            if (strong) Store<std::uint64_t>(s, 772, 0x3F0CCCCD3F0CCCCDull);
            Store<std::uint32_t>(s, 684, 0x3F4CCCCDu);
            return;
        }
        Store<std::uint32_t>(s, 684, 0x3F4CCCCDu);
        if (strong) {
            Store<std::uint64_t>(s, 676, 0x3F8000003DCCCCCDull);
            PutColor(s, 688, ResolvedSRGB(1.0f, 1.0f, 1.0f, std::bit_cast<float>(0x3EE66666u)), 0);
            Store<std::uint64_t>(s, 772, 0x3F0CCCCD3F0CCCCDull);
            return;
        }
        Store<float>(s, 676, 0.5f);
        // The face's opacity raised to 0.45 (0 when the colour is nil).
        const float opacity = s[704] == 1 ? 0.0f : Load<float>(s, 700);
        const float floor = std::bit_cast<float>(0x3EE66666u);
        PutColor(s, 688, ResolvedSRGB(1.0f, 1.0f, 1.0f, opacity <= floor ? floor : opacity), 0);
        return;
    }
    if (dark) {
        Store<float>(s, 680, Load<float>(s, 680) + (strong ? std::bit_cast<float>(0xBEB33333u) : -0.5f));
        Store<std::uint32_t>(s, 684, 0x3F333333u);
        return;
    }
    Store<std::uint32_t>(s, 684, 0x3F4CCCCDu);
    if (strong) Store<float>(s, 680, Load<float>(s, 680) + std::bit_cast<float>(0xBEB33333u));
    else Store<float>(s, 676, Load<float>(s, 676) + 0.5f);
}

// The borders by the context flags: 0x20 the button shapes, 0x10 reduced transparency, 8 increased contrast (its bool the
// first of ApplyAccessibility's, bit 16 of the word sub_195F87F08 builds), 0x800000 the shape outline.
//@re D DesignLibrary sub_195F88304
void AccessibilityBorders(Spec& spec, const ParametersContext& context, bool first, Seams& seams) {
    const std::uint64_t flags = Load<std::uint64_t>(context.Bytes, ContextFlags);
    if ((flags & 0x20) != 0) seams.Hit("AccessibilityBorders (sub_195F88304): flags 0x20, the button shapes");
    if ((flags & 0x10) != 0) seams.Hit("AccessibilityBorders: flags 0x10, the reduced transparency borders (sub_195EF6DA8)");
    if ((flags & 8) != 0) IncreasedContrastBorders(spec, context, first);
    if ((flags & 0x800000) != 0) seams.Hit("AccessibilityBorders: flags 0x800000, the shape outline (sub_195EF77A8)");
}

// ApplyAccessibility (0x195F87FA8) packs its three bools (bit 0, 8, 16) and branches to sub_195F87F08, which calls the borders
// and, when the flags hold 0x800000 without 8 or any of 0x780000, the shape outline borders.
//@re D DesignLibrary sub_195F87F08
void ApplyAccessibility(Spec& spec, const ParametersContext& context, bool first, bool, bool, Seams& seams) {
    AccessibilityBorders(spec, context, first, seams);
    const std::uint64_t flags = Load<std::uint64_t>(context.Bytes, ContextFlags);
    if ((flags & 0xF8000Full & 0xFFFFF8ull) == 0x800000) seams.Hit("ApplyShapeOutlineBorders (the flags 0x800000 alone)");
}

} // namespace Glassier::Material::Recipe
