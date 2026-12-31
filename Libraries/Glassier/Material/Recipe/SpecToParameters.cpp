// GlassSpecToParameters: the Parameters image a Spec stands for in a context, built section by
// section in the order of sub_195EE9488 (DesignLibrary, 26B131). A section is left absent (its nil
// value) where it equals its zero or default value. Notes: DesignLibrary\GlassSpecToParameters.md.
#include "RecipeInternal.h"

#include "Material/Recipe/Defaults.h"

#include <bit>
#include <cmath>
#include <initializer_list>

namespace Glassier::Material::Recipe {

namespace {

// Where the sections of Parameters sit, and the byte that says each is absent.
constexpr std::size_t ShadowAt = 24;          // 145 bytes, nil byte +144 (168)
constexpr std::size_t BlurAt = 172;           // 40, nil 212
constexpr std::size_t RefractionAt = 216;     // 52, nil 268
constexpr std::size_t FaceEffectsAt = 272;    // 84, nil 356
constexpr std::size_t EdgeBleedAt = 360;      // 106, nil when the u16 at 464 is 0x200
constexpr std::size_t TintingAt = 468;
constexpr std::size_t HighlightsAt = 488;     // 269, nil when byte +268 (756) is 2
constexpr std::size_t BlurFillAt = 760;       // 16, nil 776
constexpr std::size_t RingShadowAt = 784;     // 40, nil 824
constexpr std::size_t DarkSpecularAt = 832;   // 56, nil 888
constexpr std::size_t IntelligenceAt = 896;   // 32, nil 928
constexpr std::size_t AberrationLensingAt = 936; // 48, nil 984
constexpr std::size_t SDRAdjustmentAt = 992;  // 32, nil 1024
constexpr std::size_t ContentLensingAt = 1032;   // 48, nil 1080
constexpr std::size_t BackdropLensingAt = 1088;  // 48, nil 1136
constexpr std::size_t ControlContentLensingAt = 1144; // 24, nil 1168
constexpr std::size_t ControlDisplacementAt = 1176;   // 24, nil 1200
constexpr std::size_t ContrastEdgeAt = 1208;  // 16, nil 1224
constexpr std::size_t InnerGlowAt = 1232;     // 16, nil 1248
constexpr std::size_t RadiosityAt = 1256;     // 32, nil 1288
constexpr std::size_t SiriWaveAt = 1296;      // 348
constexpr std::size_t DimensionalityAt = 1648; // 484
constexpr std::size_t ContourGradientAt = 2136; // 48 and a u32, nil 2188

// -pi/4 (0xBFE921FB54442D18) and pi/2 (0x3FF921FB54442D18), the face light angle and what is added
// to it.
constexpr double MinusQuarterPi = std::bit_cast<double>(0xBFE921FB54442D18ull);
constexpr double HalfPi = std::bit_cast<double>(0x3FF921FB54442D18ull);

//@own: the dimension scale the function computes three times (0x195ee9540, 0x195ee96b0, 0x195ee9cf4): 48 when the dimensions are nil; else the largest, or the minimum (48 when nil) where the largest is nil
double DimensionScale(const std::uint8_t* dimensions) {
    if (dimensions[25] == 1) {
        return 48.0;
    }
    if (dimensions[24] == 1) {
        return dimensions[8] == 1 ? 48.0 : Load<double>(dimensions, 0);
    }
    return Load<double>(dimensions, 16);
}

//@own: the face light angle (0x195ee98d4..0x195ee99c8): -pi/4 unless the idiom is 4, the features byte asks for none, or (features null or 2) the Defaults' bit 0 of +156 is set
double FaceLightAngle(const ParametersContext& context) {
    if (context.Bytes[EnvironmentIdiom] == 4) {
        return 0.0;
    }
    const void* features = Load<const void*>(context.Bytes, EnvironmentFeatures);
    if (features != nullptr) {
        const std::uint8_t state = Load<std::uint8_t>(features, 16);
        if (state == 0) {
            return MinusQuarterPi;
        }
        if (state != 2) {
            return 0.0;
        }
    }
    if ((SharedDefaultsSettings().Byte12 & 1) != 0) {
        return 0.0;
    }
    return MinusQuarterPi;
}

} // namespace

//@re D DesignLibrary sub_195EE9488
bool GlassSpecToParameters(const Spec& spec, const ParametersContext& context, Parameters& result) {
    const std::uint8_t* self = spec.Bytes;
    const std::uint8_t* dimensions = context.Bytes + EnvironmentDimensions;
    alignas(16) std::uint8_t image[2192] = {};

    // The shadow's numbers, at the dimension scale.
    const double scale = DimensionScale(dimensions);
    const double shadowValue48 = ValueEvaluate(self + 88, scale);
    const float shadowCurve = CurveEvaluate(self + 40, scale);
    const double shadowValue136 = ValueEvaluate(self + 240, scale);

    // The converted sub-specs.
    alignas(8) std::uint8_t blur[40] = {};
    BlurFromSpec(context, self + 304, blur);
    alignas(8) std::uint8_t refraction[56] = {};
    RefractionFromSpec(context, self + 416, refraction);
    alignas(8) std::uint8_t edge[112] = {};
    EdgeBleedFromSpec(context, self + 520, edge);

    // The highlights' numbers.
    const double highlightsScale = DimensionScale(dimensions);
    const double highlightsAngle = AngleValueEvaluate(self + 1072, highlightsScale);
    const double highlightsValue16 = ValueEvaluate(self + 784, highlightsScale);
    const double highlightsValue136 = ValueEvaluate(self + 848, highlightsScale);

    // The blur fill floats (also the estimators' inputs).
    const float fill0 = Load<float>(self, 1164);
    const float fill1 = Load<float>(self, 1168);
    const float fill2 = Load<float>(self, 1172);
    const float fill3 = Load<float>(self, 1176);

    // The face light angle, plus pi/2 in Angle's animatable data: the dark specular's +8.
    const double lightAngle = FaceLightAngle(context);
    const double halfPiData = AngleAnimatableData(HalfPi);
    const double darkSpecularAngle = AngleWithAnimatableData(halfPiData + AngleAnimatableData(lightAngle));

    // The backdrop scale: the Spec's float (tag 0), or the estimate of the perceptual (tag 1) or the
    // resolution (other tags) estimator over the buckets whose address the Spec holds at 8.
    const std::uint32_t backdropTag = Load<std::uint32_t>(self, 4) >> 30;
    float backdropScale = 0.0f;
    if (backdropTag == 0) {
        backdropScale = Load<float>(self, 0);
    } else {
        const float blurScale = (Load<float>(blur, 0) * 0.5f) * Load<float>(blur, 20);
        const float faceFloat = self[704] == 1 ? 0.0f : Load<float>(self, 700);
        const float fillMax = std::fmax(std::fmax(fill1, fill2), fill3);
        alignas(8) std::uint8_t input[48] = {};
        alignas(8) std::uint8_t estimate[32] = {};
        if (backdropTag == 1) {
            Store<float>(input, 0, blurScale);
            Store<float>(input, 4, fillMax > 0.0f ? fill0 * 0.5f : 0.0f);
            Store<float>(input, 8, faceFloat);
            Store<float>(input, 12, fillMax > 0.0f ? fill3 : 0.0f);
            Store<std::uint32_t>(input, 16, Load<std::uint32_t>(self, 0));
            Store<std::uint64_t>(input, 24, Load<std::uint64_t>(self, 8));
            BackdropScalePerceptualEstimate(input, estimate);
            backdropScale = Load<float>(estimate, 20);
        } else {
            Store<float>(input, 0, blurScale);
            Store<float>(input, 4, faceFloat);
            Store<float>(input, 8, fillMax > 0.0f ? fill3 : 0.0f);
            Store<double>(input, 16, Load<double>(context.Bytes, EnvironmentPixelLength));
            Store<std::uint32_t>(input, 24, Load<std::uint32_t>(self, 0));
            Store<std::uint64_t>(input, 32, Load<std::uint64_t>(self, 8));
            BackdropScaleResolutionEstimate(input, estimate);
            backdropScale = Load<float>(estimate, 16);
        }
    }

    // The two lensings.
    alignas(8) std::uint8_t lensing1[72] = {};
    LensingFromSpec(context, self + 1472, lensing1);
    alignas(8) std::uint8_t lensing2[72] = {};
    LensingFromSpec(context, self + 1544, lensing2);

    const std::uint64_t flags = Load<std::uint64_t>(context.Bytes, ContextFlags);
    const float contentOpacity = (flags & 0x8000000) != 0 ? 0.0f : 1.0f;
    const std::uint64_t tintingWord = (flags & 0x2000000) != 0 ? 0 : 0x4120000000000000ull;

    // The intelligence's numbers and the control displacement.
    const double intelligenceScale = DimensionScale(dimensions);
    const float intelligence0 = Load<float>(self, 1272);
    const float intelligence4 = Load<float>(self, 1276);
    const double intelligence8 = ValueEvaluate(self + 1280, intelligenceScale);
    const double intelligence16 = ValueEvaluate(self + 1344, intelligenceScale);
    const double intelligence24 = ValueEvaluate(self + 1408, intelligenceScale);
    const double controlDimension =
        dimensions[25] == 1 ? 48.0 : (dimensions[8] == 1 ? 48.0 : Load<double>(dimensions, 0));
    const double displacement0 = dimensions[25] == 1 ? Load<double>(self, 1664) * 48.0
                                                     : controlDimension * Load<double>(self, 1664);
    const double displacement8 = Load<double>(self, 1672) * controlDimension;

    // The shadow the Spec stands for (sub_195ECF958 marks it present).
    alignas(8) std::uint8_t shadow[152] = {};
    Store<std::uint64_t>(shadow, 0, Load<std::uint64_t>(self, 152));
    Store<std::uint64_t>(shadow, 8, Load<std::uint64_t>(self, 160));
    Store<double>(shadow, 16, std::fmin(Load<double>(self, 24) * scale, 75.0));
    Store<double>(shadow, 24, Load<double>(self, 16) * scale);
    Store<std::uint64_t>(shadow, 32, 0);
    Store<std::uint64_t>(shadow, 40, Load<std::uint64_t>(self, 32));
    Store<double>(shadow, 48, shadowValue48);
    std::memcpy(shadow + 56, self + 168, 69);
    Store<float>(shadow, 128, shadowCurve);
    Store<double>(shadow, 136, shadowValue136);
    ShadowPresent(shadow);

    // The highlights the Spec stands for; byte +268 is stored 0 (present).
    alignas(8) std::uint8_t highlights[272] = {};
    Store<std::uint32_t>(highlights, 0, Load<std::uint32_t>(self, 768));
    Store<std::uint64_t>(highlights, 8, Load<std::uint64_t>(self, 760));
    Store<double>(highlights, 16, highlightsValue16);
    Store<std::uint32_t>(highlights, 24, Load<std::uint32_t>(self, 772));
    Store<double>(highlights, 32, highlightsAngle);
    Store<std::uint64_t>(highlights, 40, Load<std::uint64_t>(self, 1144));
    Store<std::uint64_t>(highlights, 48, Load<std::uint64_t>(self, 1136));
    std::memcpy(highlights + 56, self + 908, 69);
    Store<std::uint64_t>(highlights, 128, Load<std::uint64_t>(self, 1056));
    Store<double>(highlights, 136, highlightsValue136);
    Store<std::uint32_t>(highlights, 144, Load<std::uint32_t>(self, 776));
    Store<double>(highlights, 152, highlightsAngle);
    Store<std::uint64_t>(highlights, 160, Load<std::uint64_t>(self, 1144));
    Store<std::uint64_t>(highlights, 168, Load<std::uint64_t>(self, 1136));
    std::memcpy(highlights + 176, self + 980, 69);
    Store<std::uint64_t>(highlights, 248, Load<std::uint64_t>(self, 1064));
    Store<std::uint64_t>(highlights, 256, Load<std::uint64_t>(self, 1152));
    Store<std::uint32_t>(highlights, 264, Load<std::uint32_t>(self, 1160));
    highlights[268] = 0;

    // 1. The absent values, then the four leading fields.
    alignas(8) std::uint8_t shadowNil[152] = {};
    ShadowNil(shadowNil);
    std::memcpy(image + ShadowAt, shadowNil, 145);
    std::memset(image + BlurAt, 0, 40);
    image[BlurAt + 40] = 1;
    std::memset(image + RefractionAt, 0, 52);
    image[RefractionAt + 52] = 1;
    std::memset(image + FaceEffectsAt, 0, 84);
    image[FaceEffectsAt + 84] = 1;
    std::memset(image + EdgeBleedAt, 0, 96);
    Store<std::uint64_t>(image, EdgeBleedAt + 96, 0);
    Store<std::uint16_t>(image, EdgeBleedAt + 104, 0x200);
    alignas(8) std::uint8_t highlightsNil[272] = {};
    HighlightsNil(highlightsNil);
    std::memmove(image + HighlightsAt, highlightsNil, 269);
    std::memset(image + DarkSpecularAt, 0, 56);
    image[DarkSpecularAt + 56] = 1;
    std::memset(image + AberrationLensingAt, 0, 48);
    image[AberrationLensingAt + 48] = 1;
    std::memset(image + ContentLensingAt, 0, 48);
    image[ContentLensingAt + 48] = 1;
    std::memset(image + BackdropLensingAt, 0, 48);
    image[BackdropLensingAt + 48] = 1;
    alignas(8) std::uint8_t siriWave[352] = {};
    SiriWaveNil(siriWave);
    std::memmove(image + SiriWaveAt, siriWave, 348);
    alignas(8) std::uint8_t dimensionality[488] = {};
    DimensionalityNil(dimensionality);
    std::memmove(image + DimensionalityAt, dimensionality, 484);
    std::memset(image + ContourGradientAt, 0, 48);
    Store<std::uint32_t>(image, ContourGradientAt + 48, 0);
    image[ContourGradientAt + 52] = 1;
    Store<float>(image, 0, backdropScale);
    Store<std::uint64_t>(image, 8, 0);
    Store<float>(image, 16, 1.0f);
    Store<float>(image, 20, contentOpacity);

    // 2. The shadow: absent where it equals the shadow of zeros (every color absent).
    alignas(8) std::uint8_t zeroShadow[152] = {};
    zeroShadow[84] = 1;
    zeroShadow[104] = 1;
    zeroShadow[124] = 1;
    ShadowPresent(zeroShadow);
    {
        const std::uint32_t specCase = OptionalShadowCase(shadow);
        const std::uint32_t zeroCase = OptionalShadowCase(zeroShadow);
        const std::uint8_t* chosen = shadow;
        if (specCase != 1) {
            if (zeroCase != 1 && ShadowEqual(shadow, zeroShadow)) {
                chosen = shadowNil;
            }
        } else if (zeroCase == 1) {
            chosen = shadowNil;
        }
        std::memcpy(image + ShadowAt, chosen, 145);
    }

    // 3. The blur: absent where it is zero.
    {
        const std::uint8_t zero[40] = {};
        const bool nil = BlurEqual(blur, zero);
        std::memcpy(image + BlurAt, nil ? zero : blur, 40);
        image[BlurAt + 40] = nil ? 1 : 0;
    }

    // 4. The refraction: absent where its numbers are all zero.
    {
        const bool nil = Load<double>(refraction, 0) == 0.0 && Load<double>(refraction, 8) == 0.0 &&
                         Load<double>(refraction, 16) == 0.0 && Load<double>(refraction, 24) == 0.0 &&
                         Load<double>(refraction, 32) == 0.0 && Load<double>(refraction, 40) == 0.0 &&
                         Load<float>(refraction, 48) == 0.0f;
        if (nil) {
            std::memset(image + RefractionAt, 0, 52);
        } else {
            std::memcpy(image + RefractionAt, refraction, 52);
        }
        image[RefractionAt + 52] = nil ? 1 : 0;
    }

    // 5. The face effects: absent where they are the default ones.
    {
        const std::uint8_t* face = DefaultFaceEffects();
        const bool nil = Load<float>(self, 672) == Load<float>(face, 0) && YCCEqual(self + 676, face + 4) &&
                         Load<float>(self, 748) == Load<float>(face, 76) && Load<float>(self, 752) == Load<float>(face, 80);
        if (nil) {
            std::memset(image + FaceEffectsAt, 0, 84);
        } else {
            std::memcpy(image + FaceEffectsAt, self + 672, 84);
        }
        image[FaceEffectsAt + 84] = nil ? 1 : 0;
    }

    // 6. The edge bleed: absent where its numbers are zero, its YCC is the zero one and its tail does
    // not keep it; then the tinting.
    {
        alignas(8) std::uint8_t bleed[112] = {};
        std::memcpy(bleed, edge, 106);
        const std::uint16_t tail = Load<std::uint16_t>(edge, 104);
        if ((tail & 0xFF00) != 0x200 && Load<double>(edge, 0) == 0.0 && Load<double>(edge, 8) == 0.0 &&
            Load<double>(edge, 16) == 0.0 && Load<float>(edge, 24) == 0.0f && Load<float>(edge, 28) == 0.0f &&
            Load<float>(edge, 32) == 0.0f) {
            alignas(8) std::uint8_t ycc[72] = {};
            std::memcpy(ycc, edge + 36, 69);
            alignas(8) std::uint8_t zeroYCC[72] = {};
            zeroYCC[28] = 1;
            zeroYCC[48] = 1;
            zeroYCC[68] = 1;
            if (YCCEqual(ycc, zeroYCC) && (tail & 0x100) == 0) {
                std::memset(bleed, 0, 104);
                Store<std::uint16_t>(bleed, 104, 0x200);
            }
        }
        std::memcpy(image + EdgeBleedAt, bleed, 106);
    }
    Store<std::uint64_t>(image, TintingAt, 0xBF8000003F800000ull);
    Store<std::uint64_t>(image, TintingAt + 8, tintingWord);
    image[TintingAt + 16] = 0;

    // 7. The highlights: absent where they equal the highlights of zeros (every fill absent).
    {
        alignas(8) std::uint8_t zeroHighlights[272] = {};
        for (const std::size_t flag : {84, 104, 124, 204, 224, 244}) {
            zeroHighlights[flag] = 1;
        }
        zeroHighlights[268] = 0;
        const std::uint32_t specCase = OptionalHighlightsCase(highlights);
        const std::uint32_t zeroCase = OptionalHighlightsCase(zeroHighlights);
        const std::uint8_t* chosen = highlights;
        if (specCase != 1) {
            if (zeroCase != 1 && HighlightsEqual(highlights, zeroHighlights)) {
                chosen = highlightsNil;
            }
        } else if (zeroCase == 1) {
            chosen = highlightsNil;
        }
        std::memcpy(image + HighlightsAt, chosen, 269);
    }

    // 8. The intelligence.
    {
        const bool nil = intelligence0 == 0.0f && intelligence4 == 0.0f && intelligence8 == 0.0 &&
                         intelligence16 == 0.0 && intelligence24 == 0.0;
        Store<float>(image, IntelligenceAt, nil ? 0.0f : intelligence0);
        Store<float>(image, IntelligenceAt + 4, nil ? 0.0f : intelligence4);
        Store<double>(image, IntelligenceAt + 8, nil ? 0.0 : intelligence8);
        Store<double>(image, IntelligenceAt + 16, nil ? 0.0 : intelligence16);
        Store<double>(image, IntelligenceAt + 24, nil ? 0.0 : intelligence24);
        image[IntelligenceAt + 32] = nil ? 1 : 0;
    }

    const std::uint8_t zeroLensing[48] = {};

    // The background aberration lensing, from the first lensing.
    {
        alignas(8) std::uint8_t lens[48] = {};
        Store<float>(lens, 0, static_cast<float>(Load<double>(lensing1, 48)));
        Store<float>(lens, 4, static_cast<float>(Load<double>(lensing1, 56)));
        Store<float>(lens, 8, static_cast<float>(Load<double>(lensing1, 64)));
        Store<std::uint32_t>(lens, 12, Load<std::uint32_t>(lensing1, 12));
        std::memcpy(lens + 16, lensing1 + 16, 32);
        const bool nil = LensingEqual(lens, zeroLensing);
        std::memcpy(image + AberrationLensingAt, nil ? zeroLensing : lens, 48);
        image[AberrationLensingAt + 48] = nil ? 1 : 0;
    }

    // The content lensing, the Spec's six words at 1616.
    {
        alignas(8) std::uint8_t lens[48] = {};
        std::memcpy(lens, self + 1616, 48);
        const bool nil = LensingEqual(lens, zeroLensing);
        std::memcpy(image + ContentLensingAt, nil ? zeroLensing : lens, 48);
        image[ContentLensingAt + 48] = nil ? 1 : 0;
    }

    // The SDR adjustment.
    {
        const float sdr0 = Load<float>(self, 1760);
        const float sdr4 = Load<float>(self, 1764);
        const float sdr8 = Load<float>(self, 1768);
        const double sdr16 = Load<double>(self, 1776);
        const double sdr24 = Load<double>(self, 1784);
        const bool nil = sdr0 == 0.0f && sdr4 == 0.0f && sdr8 == 0.0f && sdr16 == 0.0 && sdr24 == 0.0;
        Store<float>(image, SDRAdjustmentAt, nil ? 0.0f : sdr0);
        Store<float>(image, SDRAdjustmentAt + 4, nil ? 0.0f : sdr4);
        Store<std::uint64_t>(image, SDRAdjustmentAt + 8, nil ? 0 : std::uint64_t(std::bit_cast<std::uint32_t>(sdr8)));
        Store<double>(image, SDRAdjustmentAt + 16, nil ? 0.0 : sdr16);
        Store<double>(image, SDRAdjustmentAt + 24, nil ? 0.0 : sdr24);
        image[SDRAdjustmentAt + 32] = nil ? 1 : 0;
    }

    // The backdrop lensing, from the second lensing: its first three floats are its doubles at 48,
    // 56 and 64 where the context's layers have bit 0x8000000, else the zeros at 0, 4 and 8.
    {
        const bool fromDoubles = (Load<std::uint64_t>(context.Bytes, ContextLayers) & 0x8000000) != 0;
        alignas(8) std::uint8_t lens[48] = {};
        if (fromDoubles) {
            Store<float>(lens, 0, static_cast<float>(Load<double>(lensing2, 48)));
            Store<float>(lens, 4, static_cast<float>(Load<double>(lensing2, 56)));
            Store<float>(lens, 8, static_cast<float>(Load<double>(lensing2, 64)));
        } else {
            Store<float>(lens, 0, Load<float>(lensing2, 0));
            Store<float>(lens, 4, Load<float>(lensing2, 4));
            Store<float>(lens, 8, Load<float>(lensing2, 8));
        }
        Store<std::uint32_t>(lens, 12, Load<std::uint32_t>(lensing2, 12));
        std::memcpy(lens + 16, lensing2 + 16, 32);
        const bool nil = LensingEqual(lens, zeroLensing);
        std::memcpy(image + BackdropLensingAt, nil ? zeroLensing : lens, 48);
        image[BackdropLensingAt + 48] = nil ? 1 : 0;
    }

    // The control content lensing: the second lensing's doubles at 48, 56 and 64.
    {
        const double a = Load<double>(lensing2, 48);
        const double b = Load<double>(lensing2, 56);
        const double c = Load<double>(lensing2, 64);
        const bool nil = a == 0.0 && b == 0.0 && c == 0.0;
        Store<double>(image, ControlContentLensingAt, nil ? 0.0 : a);
        Store<double>(image, ControlContentLensingAt + 8, nil ? 0.0 : b);
        Store<double>(image, ControlContentLensingAt + 16, nil ? 0.0 : c);
        image[ControlContentLensingAt + 24] = nil ? 1 : 0;
    }

    // The control displacement.
    {
        const bool nil = displacement0 == 0.0 && displacement8 == 0.0;
        Store<double>(image, ControlDisplacementAt, nil ? 0.0 : displacement0);
        Store<double>(image, ControlDisplacementAt + 8, nil ? 0.0 : displacement8);
        Store<std::uint64_t>(image, ControlDisplacementAt + 16, 0);
        image[ControlDisplacementAt + 24] = nil ? 1 : 0;
    }

    // The contrast edge, the inner glow and the radiosity: always absent.
    std::memset(image + ContrastEdgeAt, 0, 16);
    image[ContrastEdgeAt + 16] = 1;
    std::memset(image + InnerGlowAt, 0, 16);
    image[InnerGlowAt + 16] = 1;
    std::memset(image + RadiosityAt, 0, 32);
    image[RadiosityAt + 32] = 1;

    // The blur fill.
    {
        const bool nil = fill1 == 0.0f && fill0 == 0.0f && fill2 == 0.0f && fill3 == 0.0f;
        Store<float>(image, BlurFillAt, nil ? 0.0f : fill0);
        Store<float>(image, BlurFillAt + 4, nil ? 0.0f : fill1);
        Store<float>(image, BlurFillAt + 8, nil ? 0.0f : fill2);
        Store<float>(image, BlurFillAt + 12, nil ? 0.0f : fill3);
        image[BlurFillAt + 16] = nil ? 1 : 0;
    }

    // The ring shadow.
    {
        const double r0 = Load<double>(self, 1184);
        const double r8 = Load<double>(self, 1192);
        const double r16 = Load<double>(self, 1200);
        const float r24 = Load<float>(self, 1208);
        const double r32 = Load<double>(self, 1216);
        const bool nil = r0 == 0.0 && r8 == 0.0 && r16 == 0.0 && r24 == 0.0f && r32 == 0.0;
        Store<double>(image, RingShadowAt, nil ? 0.0 : r0);
        Store<double>(image, RingShadowAt + 8, nil ? 0.0 : r8);
        Store<double>(image, RingShadowAt + 16, nil ? 0.0 : r16);
        Store<std::uint64_t>(image, RingShadowAt + 24, nil ? 0 : std::uint64_t(std::bit_cast<std::uint32_t>(r24)));
        Store<double>(image, RingShadowAt + 32, nil ? 0.0 : r32);
        image[RingShadowAt + 40] = nil ? 1 : 0;
    }

    // The dark specular: absent where it is the default one (1.0 at +32, the rest zero).
    {
        alignas(8) std::uint8_t darkSpecular[56] = {};
        Store<std::uint64_t>(darkSpecular, 0, Load<std::uint64_t>(self, 1224));
        Store<double>(darkSpecular, 8, darkSpecularAngle);
        Store<std::uint64_t>(darkSpecular, 16, Load<std::uint64_t>(self, 1232));
        Store<std::uint64_t>(darkSpecular, 24, Load<std::uint64_t>(self, 1240));
        Store<std::uint64_t>(darkSpecular, 32, Load<std::uint64_t>(self, 1248));
        Store<std::uint64_t>(darkSpecular, 40, Load<std::uint64_t>(self, 1256));
        Store<std::uint64_t>(darkSpecular, 48, Load<std::uint64_t>(self, 1264));
        alignas(8) std::uint8_t defaultDarkSpecular[56] = {};
        Store<double>(defaultDarkSpecular, 32, 1.0);
        const bool nil = DarkSpecularEqual(darkSpecular, defaultDarkSpecular);
        if (nil) {
            std::memset(darkSpecular, 0, 56);
        }
        std::memcpy(image + DarkSpecularAt, darkSpecular, 56);
        image[DarkSpecularAt + 56] = nil ? 1 : 0;
    }

    // 9. The result; the Spec's adaptivity applies where it is present and the options ask for it.
    std::memcpy(result.Bytes, image, ParametersSize);
    const std::uint64_t adaptivity = Load<std::uint64_t>(self, 1704);
    const bool adaptivityApplies = (~adaptivity & 0xFF0000000000ull) != 0 && (context.Bytes[ContextOptions] & 8) != 0;
    return !adaptivityApplies;
}

} // namespace Glassier::Material::Recipe
