// DesignLibrary's BackgroundFilter (26B131): the 600-byte value the background layer builds from the
// Parameters, and the inputs BackgroundFilter.resolve sets on the glassBackground CAFilter. The
// inputs are named by -[DLCAFilter setInput:forInput:]'s switch; sub_195E9B5C4,
// sub_195E9A96C and resolve (0x195E9B33C) are the same on 26A434.
#include "RecipeInternal.h"

#include <Glassier/Material/GlassRecipe.h>

#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace Glassier::Material::Recipe {
namespace {

// -[DLCAFilter setInput:forInput:]: the key of input `index`.
constexpr const char* InputKeys[71] = {
    "inputBleedAmount", "inputBleedBlurRadius", "inputBleedColorMatrixBlack", "inputBleedColorMatrixFillColor",
    "inputBleedColorMatrixSaturation", "inputBleedColorMatrixWhite", "inputBleedDarkenBlend", "inputBleedDistance0",
    "inputBleedDistance1", "inputBleedHeight", "inputBleedOpacity", "inputBlurDistance0", "inputBlurDistance1",
    "inputBlurDistance2", "inputBlurDistance3", "inputBlurOpacity0", "inputBlurOpacity1", "inputBlurOpacity2",
    "inputBlurOpacity3", "inputBlurRadius", "inputClamp", "inputClampPreserveHue", "inputFaceColorMatrixBlack",
    "inputFaceColorMatrixFillColor", "inputFaceColorMatrixMaxLuma", "inputFaceColorMatrixMaxLumaSDR",
    "inputFaceColorMatrixSaturation", "inputFaceColorMatrixWhite", "inputFaceOpacity", "inputInnerRefractionAmount",
    "inputInnerRefractionHeight", "inputMaxHeadroom", "inputOuterRefractionAmount", "inputOuterRefractionHeight",
    "inputRefractionDistance0", "inputRefractionDistance1", "inputRefractionOpacity", "inputSDRGradientDistance0",
    "inputSDRGradientDistance1", "inputSDRHoldingToneEnabled", "inputSDRHoldingToneWhite", "inputSDRShadowOpacity",
    "inputShadowAmount", "inputShadowBlurRadius", "inputShadowColorMatrixBlack", "inputShadowColorMatrixFillColor",
    "inputShadowColorMatrixSaturation", "inputShadowColorMatrixWhite", "inputShadowDistanceOffset", "inputShadowHeight",
    "inputShadowOffset", "inputShadowOpacity", "inputShadowRadius", "inputShadowVibrancyContribution",
    "inputSourceSublayerName", "inputRingShadowOffset", "inputRingShadowStrokeWidth", "inputRingShadowBlurRadius",
    "inputRingShadowOpacity", "inputRingShadowMask", "inputKeyFillHighlightHeight", "inputKeyFillHighlightAngle",
    "inputKeyFillHighlightSpread", "inputKeyFillHighlightSpreadSDR", "inputKeyFillHighlightAmount",
    "inputKeyFillHighlightEffectOffset", "inputKeyFillHighlightColorBias", "inputBlurFillBlurRadius",
    "inputBlurFillLightenOpacity", "inputBlurFillDarkenOpacity", "inputBlurFillNormalOpacity"};

//@own: marks a YCC's three fills absent (its bytes +28, +48, +68)
void NoFills(std::uint8_t* ycc) {
    ycc[28] = 1;
    ycc[48] = 1;
    ycc[68] = 1;
}

//@own: appends one input of a kind with its values
void Put(std::vector<FilterInput>& inputs, int index, FilterInput::Kind kind, double a, double b = 0.0, double c = 0.0,
         double d = 0.0) {
    FilterInput input;
    input.Key = InputKeys[index];
    input.Type = kind;
    input.Value[0] = a;
    input.Value[1] = b;
    input.Value[2] = c;
    input.Value[3] = d;
    inputs.push_back(input);
}

//@own: Color.Resolved.cgColor of an optional color: red and green at `color`, blue and alpha at `blue`, nil when the byte at `absent` is 1
void PutColor(std::vector<FilterInput>& inputs, int index, const std::uint8_t* v, std::size_t color, std::size_t blue,
              std::size_t absent) {
    if (v[absent] == 1) {
        Put(inputs, index, FilterInput::Kind::NilColor, 0.0);
        return;
    }
    Put(inputs, index, FilterInput::Kind::Color, Load<float>(v, color), Load<float>(v, color + 4), Load<float>(v, blue),
        Load<float>(v, blue + 4));
}

} // namespace

// The BackgroundFilter the background layer filters its group with: each effect the Parameters
// have, and where they have none, zeros (a missing shadow or edge bleed has no fills, a missing
// edge bleed does not darken, a missing face is the default face).
//@re D DesignLibrary sub_195E9C6AC
void BackgroundFilterFromParameters(const Parameters& parameters, std::uint64_t flags, const void* features,
                                    BackgroundFilterValue& result, Seams& seams) {
    const std::uint8_t* p = parameters.Bytes;
    std::uint8_t* v = result.Bytes;
    std::memset(v, 0, sizeof result.Bytes);
    if (OptionalShadowCase(p + ParametersShadow) == 1) NoFills(v + 8 + 56);
    else std::memcpy(v + 8, p + ParametersShadow, 144);
    if (p[ParametersBlur + 40] != 1) std::memcpy(v + 152, p + ParametersBlur, 40);
    if (p[ParametersRefraction + 52] != 1) std::memcpy(v + 192, p + ParametersRefraction, 52);
    if (p[ParametersFace + 84] == 1) std::memcpy(v + 244, DefaultFaceEffects(), 84);
    else std::memcpy(v + 244, p + ParametersFace, 84);
    if (p[ParametersEdgeBleed + 105] == 2) {
        NoFills(v + 328 + 36);
        v[328 + 105] = 0;
    } else {
        std::memcpy(v + 328, p + ParametersEdgeBleed, 106);
    }
    if (p[ParametersBlurFill + 16] != 1) std::memcpy(v + 436, p + ParametersBlurFill, 16);
    if (p[ParametersRingShadow + 40] != 1) std::memcpy(v + 456, p + ParametersRingShadow, 40);
    if (p[ParametersDarkSpecular + 56] == 1) {
        // xmmword_195F94AC0 (a double 1.0, then zeros) goes in its place; where in the 56 bytes is not read.
        seams.Hit("BackgroundFilter: a nil dark specular (xmmword_195F94AC0)");
    } else {
        std::memcpy(v + 496, p + ParametersDarkSpecular, 56);
    }
    if (p[ParametersSDRAdjustment + 32] != 1) std::memcpy(v + 552, p + ParametersSDRAdjustment, 32);
    Store<std::uint64_t>(v, 584, flags);
    Store<const void*>(v, 592, features);
}

// The clamp: the linear value of the face's sRGB-encoded white (+252), at least one; none when the
// flags' bit 21 (byte 586, bit 5) is set.
//@re D DesignLibrary sub_195E9A96C
bool ClampLimit(const BackgroundFilterValue& value, float& limit) {
    if ((value.Bytes[586] & 0x20) != 0) return false;
    const float encoded = Load<float>(value.Bytes, 252);
    const float magnitude = encoded <= 0.0f ? -encoded : encoded;
    float linear;
    if (magnitude <= 0.04045f) linear = magnitude * 0.077399f;
    else linear = magnitude != 1.0f ? std::pow(magnitude * 0.94787f + 0.052133f, 2.4f) : 1.0f;
    if (encoded <= 0.0f) linear = -linear;
    limit = std::fmax(linear, 1.0f);
    return true;
}

// The inputs, in the order the function sets them; the source sublayer is the filter's layer index.
//@re D DesignLibrary sub_195E9B5C4
std::vector<FilterInput> BackgroundFilterInputs(const BackgroundFilterValue& value) {
    using K = FilterInput::Kind;
    const std::uint8_t* v = value.Bytes;
    const auto f = [v](std::size_t at) { return double(Load<float>(v, at)); };
    const auto d = [v](std::size_t at) { return Load<double>(v, at); };
    std::vector<FilterInput> in;
    in.reserve(71);
    Put(in, 54, K::SublayerIndex, double(Load<std::uint64_t>(v, 0)));
    Put(in, 50, K::Size, d(8), d(16));
    Put(in, 42, K::Double, d(24));
    Put(in, 49, K::Double, d(32));
    Put(in, 48, K::Double, d(40));
    Put(in, 43, K::Double, d(48));
    Put(in, 52, K::Double, d(56));
    Put(in, 44, K::Float, f(64));
    Put(in, 47, K::Float, f(68));
    Put(in, 46, K::Float, f(72));
    PutColor(in, 45, v, 76, 84, 92);
    Put(in, 51, K::Float, f(136));
    Put(in, 53, K::Double, d(144));
    Put(in, 19, K::Float, double(Load<float>(v, 152) * 0.5f));
    Put(in, 11, K::Float, f(156));
    Put(in, 12, K::Float, f(160));
    Put(in, 13, K::Float, f(164));
    Put(in, 14, K::Float, f(168));
    const float blurOpacity = Load<float>(v, 188);
    Put(in, 15, K::Float, double(Load<float>(v, 172) * blurOpacity));
    Put(in, 16, K::Float, double(Load<float>(v, 176) * blurOpacity));
    Put(in, 17, K::Float, double(Load<float>(v, 180) * blurOpacity));
    Put(in, 18, K::Float, double(Load<float>(v, 184) * blurOpacity));
    Put(in, 29, K::Double, d(200));
    Put(in, 30, K::Double, d(192));
    Put(in, 32, K::Double, d(216));
    Put(in, 33, K::Double, d(208));
    Put(in, 34, K::Double, d(224));
    Put(in, 35, K::Double, d(232));
    Put(in, 36, K::Float, f(240));
    Put(in, 28, K::Float, f(244));
    Put(in, 22, K::Float, f(248));
    Put(in, 27, K::Float, f(252));
    Put(in, 26, K::Float, f(256));
    PutColor(in, 23, v, 260, 268, 276);
    Put(in, 24, K::Float, f(320));
    Put(in, 25, K::Float, f(324));
    Put(in, 0, K::Double, d(328));
    Put(in, 9, K::Double, d(336));
    Put(in, 1, K::Double, d(344));
    Put(in, 10, K::Float, f(352));
    Put(in, 7, K::Float, f(356));
    Put(in, 8, K::Float, f(360));
    Put(in, 2, K::Float, f(364));
    Put(in, 5, K::Float, f(368));
    Put(in, 4, K::Float, f(372));
    PutColor(in, 3, v, 376, 384, 392);
    Put(in, 6, K::Bool, v[433] != 0 ? 1.0 : 0.0);
    Put(in, 67, K::Float, double(Load<float>(v, 436) * 0.5f));
    Put(in, 68, K::Float, f(440));
    Put(in, 69, K::Float, f(444));
    Put(in, 70, K::Float, f(448));
    Put(in, 55, K::Double, d(456));
    Put(in, 56, K::Double, d(464));
    Put(in, 57, K::Double, d(472));
    Put(in, 58, K::Float, f(480));
    Put(in, 59, K::Double, d(488));
    Put(in, 60, K::Double, d(496));
    Put(in, 61, K::Double, d(504));
    Put(in, 62, K::Double, d(512));
    Put(in, 63, K::Double, d(520));
    Put(in, 64, K::Double, d(528));
    Put(in, 65, K::Double, d(536));
    Put(in, 66, K::Double, d(544));
    Put(in, 39, K::Bool, (Load<float>(v, 560) != 1.0f || Load<float>(v, 556) != 0.0f) ? 1.0 : 0.0);
    Put(in, 31, K::Float, f(552));
    Put(in, 37, K::Double, d(568));
    Put(in, 38, K::Double, d(576));
    Put(in, 40, K::Float, f(560));
    Put(in, 41, K::Float, f(556));
    float clamp = 0.0f;
    if (ClampLimit(value, clamp)) {
        Put(in, 20, K::Float, double(clamp));
        Put(in, 21, K::Bool, 0.0);
    }
    return in;
}

namespace {

// sub_195EB6150: 1.65 + 0.05 (min(a, 1) - 0.505) / 0.495 from 0.505 on; below it 1.65 + 0.3 log(2 max(a - 0.005, 0)),
// at least 0, and 0 at or below 0.005.
//@re D DesignLibrary sub_195EB6150
double ExpansionOf(float a) {
    const double v1 = a;
    if (a >= 0.505) return (std::fmin(v1, 1.0) + -0.505) / 0.495 * 0.05 + 1.65;
    double result = 0.0;
    if (v1 > 0.005) {
        double v3 = v1 + -0.005;
        if (v1 + -0.005 < 0.0) v3 = 0.0;
        result = static_cast<double>(std::log(static_cast<long double>(v3 + v3))) * 0.3 + 1.65;
        if (result < 0.0) return 0.0;
    }
    return result;
}

} // namespace

// GlassMaterialProvider.Defaults on a customer install (sub_195F383D4, its values sub_195F39974 with isInternalInstall()
// false): no observer (+16 nil), so the getters read the values at +156 (1) and +220 (0); liveTuning (byte_1EDA46DE0,
// sub_195F38330) false.
//@re D DesignLibrary sub_195E9AA24
double BackgroundFilterSdfBackdropMargin(const BackgroundFilterValue& value) {
    const std::uint8_t* self = value.Bytes;
    constexpr std::uint8_t kDefaults156 = 1, kDefaults220 = 0;
    constexpr bool kLiveTuning = false;
    const auto d = [&](std::size_t at) { return Load<double>(self, at); };
    const auto f = [&](std::size_t at) { return Load<float>(self, at); };
    const double v3 = d(8), v4 = d(16), v5 = d(24), v6 = d(40), v7 = d(56);
    const float v2 = f(136);
    const double v79 = d(144);
    const float v77 = f(152), v83 = f(156), v84 = f(160), v85 = f(164), v73 = f(168);
    float v8 = f(176);
    const float v80 = f(172), v81 = f(180);
    const float v9 = f(188), v82 = f(184);
    const double v86 = d(200), v78 = d(208), v91 = d(216);
    const double v88 = d(328), v70 = d(344), v71 = d(336);
    const float v87 = f(352), v72 = f(436), v89 = f(440), v75 = f(444), v76 = f(240), v74 = f(448);
    const double v90 = d(536);
    const std::uint64_t v10 = Load<std::uint64_t>(self, 584);
    const std::uint8_t* const v11 = Load<const std::uint8_t*>(self, 592);

    double v14, v15, v16, v17, v18, v19, v20, v21, v30 = 0.0, v47, v48, v49 = 0.0, v50 = 0.0, v54, v55, v56, v57, v58, v59,
                                                   v60, v61, result, v68, v69;
    float v22 = 0.0f, v23 = 0.0f, v24 = 0.0f, v25 = 0.0f, v26, v27 = 0.0f, v28 = 0.0f, v29 = 0.0f, v31 = 0.0f, v32, v40, v41,
          v42 = 0.0f, v51 = 0.0f, v52, v53, v67;

    v14 = ExpansionOf(v2);
    v15 = std::fabs(v5);
    v16 = -v6;
    if (v6 >= 0.0) v16 = 0.0;
    v17 = v15 + v16;
    v18 = v7 * v14;
    if (v17 > v18) v18 = v17;
    v19 = std::fabs(v3);
    v20 = std::fabs(v4);
    if (v19 <= v20) v19 = v20;
    v21 = v19 + v18;
    if (v2 <= 0.0f || v79 <= 0.0) {
        v21 = v21 * 0.0;
        if (v9 < 0.0f) {
            v22 = v81;
            v23 = v85;
            v24 = v83;
            if (v80 < 0.0f) {
                v27 = 0.0f;
                v28 = v84;
                if (v8 >= 0.0f) goto LABEL_47;
                if (v81 < 0.0f) {
                    v29 = v82;
                    if (v82 < 0.0f) v29 = 0.0f;
                    goto LABEL_32;
                }
                goto LABEL_49;
            }
            if (v80 > v8) v8 = v80;
            v27 = 0.0f;
            goto LABEL_46;
        }
        goto LABEL_27;
    }
    if (v9 >= 0.0f) goto LABEL_27;
    v22 = v81;
    if (v80 >= 0.0f) {
        v27 = 0.0f;
        v23 = v85;
        v24 = v83;
        if (v80 > v8) {
            if (v80 > v81) {
                v25 = v82;
                if (v80 > v82) v25 = v80;
                goto LABEL_44;
            }
            goto LABEL_190;
        }
        goto LABEL_46;
    }
    v23 = v85;
    v24 = v83;
    if (v8 < 0.0f) {
        if (v81 > v82) v25 = v81;
        else v25 = v82;
        v26 = 0.0f;
        if (v82 >= 0.0f) v26 = v82;
        if (v81 < 0.0f) v25 = v26;
        goto LABEL_44;
    }
    if (v8 > v81) v22 = v8;
    v27 = 0.0f;
    goto LABEL_190;

LABEL_27:
    v27 = v9;
    v23 = v85;
    v24 = v83;
    v22 = v81;
    if (v80 < 0.0f) {
        v28 = v84;
        if (v8 >= 0.0f) goto LABEL_47;
        if (v81 < 0.0f) {
            v29 = 0.0f;
            if (v82 >= 0.0f) v29 = v82;
            goto LABEL_32;
        }
        goto LABEL_49;
    }
    if (v80 > v8) v8 = v80;
LABEL_46:
    v28 = v84;
LABEL_47:
    if (v8 > v22) v22 = v8;
LABEL_49:
    v30 = v88;
    goto LABEL_50;
LABEL_32:
    v30 = v88;
    v31 = v29 * v27;
    if (v11 == nullptr) goto LABEL_55;
    goto LABEL_53;
LABEL_44:
    v30 = v88;
    v28 = v84;
    v31 = v25 * 0.0f;
    if (v11 == nullptr) goto LABEL_55;
    goto LABEL_53;
LABEL_190:
    v30 = v88;
    v28 = v84;
LABEL_50:
    v32 = v82;
    if (v22 > v82) v32 = v22;
    v31 = v32 * v27;
    if (v11 != nullptr) goto LABEL_53;
LABEL_55:
    if (kDefaults156 != 1) goto LABEL_69;
LABEL_61:
    if ((kDefaults220 & 1) == 0) goto LABEL_69;
    v40 = (v77 >= 0.0f ? v77 : 0.0f) * v31;
    v41 = static_cast<float>(ExpansionOf(1.0f));
    v42 = v40 * v41;
    goto LABEL_103;
LABEL_69:
    if (v11 == nullptr) goto LABEL_72;
    goto LABEL_70;
LABEL_53:
    if (v11[16] != 0) {
        if (v11[16] != 2) goto LABEL_61;
        goto LABEL_55;
    }
LABEL_70:
    if (v11[16] == 0) goto LABEL_86;
    if (v11[16] != 2) goto LABEL_76;
LABEL_72:
    if ((kDefaults156 & 1) == 0) goto LABEL_86;
    goto LABEL_76;
LABEL_86:
    if (v24 >= 0.0f) {
        if (v24 > v28) v28 = v24;
    } else if (v28 < 0.0f) {
        if (v23 < 0.0f) {
            v51 = 0.0f;
            if (v73 >= 0.0f) v51 = v73;
            goto LABEL_98;
        }
        goto LABEL_96;
    }
    if (v28 > v23) v23 = v28;
LABEL_96:
    v51 = v73;
    if (v23 > v73) v51 = v23;
LABEL_98:
    v52 = 0.0f;
    if (v77 >= 0.0f) v52 = v77;
    v53 = static_cast<float>(static_cast<double>(static_cast<float>(static_cast<float>(v31 * v52) * 2.8f)) + 8.0);
    if (v53 >= v51) v42 = v51;
    else v42 = v53;
LABEL_103:
    if (v91 == 0.0 || v78 == 0.0 || v76 == 0.0f) {
        v55 = v91 * 0.0;
        v54 = v86;
        if (v86 >= 0.0) goto LABEL_107;
    } else {
        v54 = v86;
        v55 = v91;
        if (v86 >= 0.0) goto LABEL_107;
    }
    if (v55 < 0.0) v49 = 0.0;
    else v49 = v55;
    v50 = std::fabs(v30);
    if (v11 != nullptr) goto LABEL_146;
    goto LABEL_148;
LABEL_107:
    if (v54 > v55) v49 = v54;
    else v49 = v55;
    v50 = std::fabs(v30);
    if (v11 != nullptr) goto LABEL_146;
    goto LABEL_148;
LABEL_76:
    if (v91 != 0.0) {
        v56 = 0.0;
        v57 = v91 * 0.0;
        if (v91 * 0.0 < 0.0) v58 = 0.0;
        else v58 = v91 * 0.0;
        v42 = 0.0f;
        if (v86 > v57) v59 = v86;
        else v59 = v91 * 0.0;
        if (v86 >= 0.0) v58 = v59;
        if (v57 < 0.0) v60 = 0.0;
        else v60 = v91 * 0.0;
        if (v86 > v57) v57 = v86;
        if (v86 < 0.0) v57 = v60;
        if (v91 >= 0.0) v56 = v91;
        if (v86 > v91) v61 = v86;
        else v61 = v91;
        if (v86 >= 0.0) v56 = v61;
        if (v76 == 0.0f) v56 = v57;
        if (v78 == 0.0) v49 = v58;
        else v49 = v56;
        v50 = std::fabs(v30);
        if (v11 != nullptr) goto LABEL_146;
        goto LABEL_148;
    }
    // v91 is +0 or -0 here: its bits under the mask of -NaN cleared (vbslq_s8 with 0), +0.
    v47 = 0.0;
    v42 = 0.0f;
    if (v86 > v47) v48 = v86;
    else v48 = v47;
    if (v86 >= 0.0) v49 = v48;
    else v49 = v47;
    v50 = std::fabs(v30);
    if (v11 == nullptr) goto LABEL_148;
LABEL_146:
    if (v11[16] != 0) {
        if (v11[16] == 2) goto LABEL_148;
        goto LABEL_154;
    }
LABEL_148:
    if (kDefaults156 != 1) goto LABEL_158;
LABEL_154:
    if ((kDefaults220 & 1) != 0) v50 = v50 + v70 * ExpansionOf(1.0f);
LABEL_158:
    if (v87 == 0.0f || v30 == 0.0 || v71 == 0.0) {
        result = 0.0;
        v50 = v50 * 0.0;
        if (v89 <= 0.0f && v75 <= 0.0f) {
            if (v74 <= 0.0f) goto LABEL_176;
        }
    } else if (v89 <= 0.0f && v75 <= 0.0f) {
        result = 0.0;
        if (v74 <= 0.0f) goto LABEL_176;
    }
    result = 0.0;
    if ((v10 & 0x20000002) == 2) {
        if (kLiveTuning) throw std::logic_error("BackgroundFilterSdfBackdropMargin: live tuning's override (sub_195EA0094) is not read");
        v67 = 1.0f;
        result = static_cast<float>(v72 * v67);
    }
LABEL_176:
    v68 = v49 + v42;
    v69 = -v90;
    if (v90 > 0.0) v69 = 0.0;
    if (v21 > v68) v68 = v21;
    if (v68 <= v50) v68 = v50;
    if (v68 > result) result = v68;
    if (result <= v69) return v69;
    return result;
}

} // namespace Glassier::Material::Recipe
