// GlassMaterialProvider.Parameters.AnimatableData (2285 bytes) on 26B131: the setter that writes it back
// into a Parameters (2189 bytes), its scale(by:) and its +=, on Apple's byte images.
// Notes: DesignLibrary\ParametersAnimatable26B131.md, SwiftUICore\ColorMix26B131.md.
//
// The AnimatableData's parts (offset, nil byte):
//   +0 three floats (scale, platter and content opacity)       +16 shadow (case at +148)
//   +160 blur (+200)          +208 refraction (+256)          +272 face (+352)
//   +368 edge bleed (+480)    +496 tinting (+512)             +528 highlights (case at +816)
//   +832 blur fill (+848)     +864 ring shadow (+900)         +912 dark specular (+968)
//   +976 SDR adjustment (+1008)  +1024 content lensing (+1088)  +1104 backdrop lensing (+1168)
//   +1184 control content lensing (+1216)  +1232 control displacement (+1264)
//   +1280 contrast edge (+1296)  +1312 inner glow (+1328)  +1344 radiosity (+1376)
//   +1392 intelligence (+1412)   +1424 background aberration lensing (+1488)
//   +1504 Siri wave (case at +1696)  +1712 dimensionality highlights (case at +2212)
//   +2224 contour gradient (+2284)
// A "case" is Swift's optional case of a part whose nil byte is not a plain 0/1 flag: 0 when the
// byte is 0, the part's first word plus one otherwise; 1 means nil.
#include "RecipeInternal.h"

#include <Glassier/Material/GlassMix.h>
#include <Glassier/Material/RegularRecipe.h>

#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>

// Apple's arm64 code has no fused multiply-adds here.
#pragma clang fp contract(off)

namespace Glassier::Material::Recipe {

namespace {

// ---------------------------------------------------------------------------------------------
// Vector arithmetic in the byte image.

//@own: n floats at offset times a Float factor (FMUL .4S/.2S/S by a lane)
void MulFloats(std::uint8_t* p, std::size_t offset, std::size_t n, float s) {
    for (std::size_t i = 0; i < n; ++i) {
        Store<float>(p, offset + 4 * i, Load<float>(p, offset + 4 * i) * s);
    }
}

//@own: n doubles at offset times a Double factor (FMUL .2D/D)
void MulDoubles(std::uint8_t* p, std::size_t offset, std::size_t n, double f) {
    for (std::size_t i = 0; i < n; ++i) {
        Store<double>(p, offset + 8 * i, Load<double>(p, offset + 8 * i) * f);
    }
}

//@own: a SIMD3<Float> slot (16 bytes): three floats times s, the fourth lane written 0 (INS V.S[3], WZR lane)
void MulVector3(std::uint8_t* p, std::size_t offset, float s) {
    MulFloats(p, offset, 3, s);
    Store<float>(p, offset + 12, 0.0f);
}

//@own: n floats at offset, lhs += rhs (FADD is commutative bit for bit on non-NaN values)
void AddFloats(std::uint8_t* lhs, const std::uint8_t* rhs, std::size_t offset, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
        Store<float>(lhs, offset + 4 * i, Load<float>(rhs, offset + 4 * i) + Load<float>(lhs, offset + 4 * i));
    }
}

//@own: n doubles at offset, lhs += rhs
void AddDoubles(std::uint8_t* lhs, const std::uint8_t* rhs, std::size_t offset, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) {
        Store<double>(lhs, offset + 8 * i, Load<double>(rhs, offset + 8 * i) + Load<double>(lhs, offset + 8 * i));
    }
}

//@own: a SIMD3<Float> slot, lhs += rhs, the fourth lane written 0
void AddVector3(std::uint8_t* lhs, const std::uint8_t* rhs, std::size_t offset) {
    AddFloats(lhs, rhs, offset, 3);
    Store<float>(lhs, offset + 12, 0.0f);
}

//@own: a double at offset, lhs += rhs, and the 8 bytes after it written 0 (a Q register with D[1] = 0)
void AddDoublePadded(std::uint8_t* lhs, const std::uint8_t* rhs, std::size_t offset) {
    Store<double>(lhs, offset, Load<double>(rhs, offset) + Load<double>(lhs, offset));
    Store<std::uint64_t>(lhs, offset + 8, 0);
}

//@own: a double at offset times f, and the 8 bytes after it written 0
void MulDoublePadded(std::uint8_t* p, std::size_t offset, double f) {
    Store<double>(p, offset, f * Load<double>(p, offset));
    Store<std::uint64_t>(p, offset + 8, 0);
}

// ---------------------------------------------------------------------------------------------
// The optional cases of the parts whose nil is not a plain byte (0 present, word + 1 when the byte is set).

// The shadow's data (133 bytes): byte +132.
//@re D DesignLibrary sub_195ECDA74
std::uint32_t ShadowDataCase(const std::uint8_t* shadow) {
    return shadow[132] != 0 ? Load<std::uint32_t>(shadow, 0) + 1 : 0;
}

// The highlights' data (289 bytes): byte +288.
//@re D DesignLibrary sub_195ECDA90
std::uint32_t HighlightsDataCase(const std::uint8_t* highlights) {
    return highlights[288] != 0 ? Load<std::uint32_t>(highlights, 0) + 1 : 0;
}

// The Siri wave's data (193 bytes): byte +192.
//@re D DesignLibrary sub_195ECDAAC
std::uint32_t SiriWaveDataCase(const std::uint8_t* siriWave) {
    return siriWave[192] != 0 ? Load<std::uint32_t>(siriWave, 0) + 1 : 0;
}

// The dimensionality highlights' data (501 bytes): byte +500.
//@re D DesignLibrary sub_195ECDAC8
std::uint32_t DimensionalityDataCase(const std::uint8_t* dimensionality) {
    return dimensionality[500] != 0 ? Load<std::uint32_t>(dimensionality, 0) + 1 : 0;
}

// ---------------------------------------------------------------------------------------------
// Colours.

// SwiftUI's Color.Resolved.animatableData setter: the four values times 2^-7 (0x3C000000). With
// legacyInterpolation (the once 0x19084f1a8: a program built before Semantics.v6) they are the color.
// Otherwise the three LMS' values are divided by the opacity when it is not 0 (a multiply by the
// Float 1 / opacity), cubed, and taken back to linear sRGB by the inverse rows (qword_19138E3F8..E40C
// and the immediates 0x3FDA931E, 0xBB897F53, 0xBF34133E); the opacity is kept. Float throughout.
//@re D SwiftUICore _$s7SwiftUI5ColorV8ResolvedV14animatableDataAA14AnimatablePairVySfAHySfAHyS2fGGGvs
void ColorFromAnimatableData(const float* data, float* color, bool legacyInterpolation) {
    const float scale = std::bit_cast<float>(0x3C000000u); // 0.0078125
    float l = data[0] * scale;
    float m = data[1] * scale;
    float s = data[2] * scale;
    const float opacity = data[3] * scale;
    if (legacyInterpolation) {
        color[0] = l;
        color[1] = m;
        color[2] = s;
        color[3] = opacity;
        return;
    }
    if (opacity != 0.0f) {
        const float inverse = 1.0f / opacity;
        l = l * inverse;
        m = m * inverse;
        s = s * inverse;
    }
    const float l3 = l * (l * l);
    const float m3 = m * (m * m);
    const float s3 = s * (s * s);
    const float sBlue = s3 * std::bit_cast<float>(0x3FDA931Eu);           // 1.7076147
    const float lRed = l3 * std::bit_cast<float>(0x408274ABu);            // 4.0767417
    const float mGreen = m3 * std::bit_cast<float>(0x40270644u);          // 2.6097574
    const float mRed = m3 * std::bit_cast<float>(0x4053B18Cu);            // 3.3077116
    const float lGreen = l3 * std::bit_cast<float>(0x3FA25C2Du);          // 1.268438
    const float sRed = std::bit_cast<float>(0x3E6C8362u) * s3;            // 0.23096994
    const float sGreen = std::bit_cast<float>(0x3EAEC16Au) * s3;          // 0.34131938
    const float red = (lRed - mRed) + sRed;
    const float green = (mGreen - lGreen) - sGreen;
    const float lBlue = std::bit_cast<float>(0xBB897F53u) * l3;           // -0.0041960864
    const float mBlue = std::bit_cast<float>(0xBF34133Eu) * m3;           // -0.7034186
    const float blue = sBlue + (lBlue + mBlue);
    color[0] = red;
    color[1] = green;
    color[2] = blue;
    color[3] = opacity;
}

// The three floats and three optional colours of a YCC (69 bytes) from 64 bytes of data: the floats
// from data +0, +4, +8 (+12 unused); each colour from 16 data bytes (+16, +32, +48) through
// Color.Resolved(.sRGB, 0, 0, 0, 0) and the animatableData setter, which writes all four components;
// a colour whose opacity comes back 0 is nil (zeros, its nil byte +28, +48, +68 set).
//@re D DesignLibrary sub_195EC5034
void YCCFromAnimatableData(std::uint8_t* ycc, const std::uint8_t* data) {
    std::memcpy(ycc, data, 12);
    for (std::size_t i = 0; i < 3; ++i) {
        float values[4];
        std::memcpy(values, data + 16 + 16 * i, 16);
        float color[4];
        // legacyInterpolation is false for a program built against the current SDK (ColorMix26B131.md).
        ColorFromAnimatableData(values, color, false);
        const std::size_t at = 12 + 20 * i;
        if (color[3] == 0.0f) {
            std::memset(ycc + at, 0, 16);
            ycc[at + 16] = 1;
        } else {
            std::memcpy(ycc + at, color, 16);
            ycc[at + 16] = 0;
        }
    }
}

// ---------------------------------------------------------------------------------------------
// The setter's parts. Each takes its data part and writes its Parameters section with the nil byte.

// The shadow (145 bytes from 133): a Shadow built from the zero one (its three colours nil): +0..+56
// the data's seven doubles, +136 the data's +56, the YCC +56 from data +64, the float +128 from +128.
// Nil when the data is nil (case 1) or the built Shadow equals the zero one (sub_195ED8700).
//@re D DesignLibrary sub_195EBC3D0
void ShadowFromAnimatableData(const std::uint8_t* data, std::uint8_t* shadow) {
    alignas(8) std::uint8_t zero[145] = {};
    zero[84] = 1;
    zero[104] = 1;
    zero[124] = 1;
    if (ShadowDataCase(data) == 1) {
        ShadowNil(shadow);
        return;
    }
    alignas(8) std::uint8_t built[145];
    std::memcpy(built, zero, sizeof built);
    std::memcpy(built, data, 56);
    std::memcpy(built + 136, data + 56, 8);
    YCCFromAnimatableData(built + 56, data + 64);
    Store<float>(built, 128, Load<float>(data, 128));
    if (ShadowEqual(built, zero)) {
        ShadowNil(shadow);
        return;
    }
    std::memcpy(shadow, built, 144);
    ShadowPresent(shadow);
}

// The blur (41 bytes from 41): ten floats, the Parameters' first from data +32, then data +0..+28,
// then data +36. Nil when the data is nil or all ten equal 0 (sub_195ED869C against zeros).
//@re D DesignLibrary sub_195EBC5B8
void BlurFromAnimatableData(const std::uint8_t* data, std::uint8_t* blur) {
    alignas(8) std::uint8_t built[40];
    std::memcpy(built, data + 32, 4);
    std::memcpy(built + 4, data, 32);
    std::memcpy(built + 36, data + 36, 4);
    alignas(8) const std::uint8_t zero[40] = {};
    if (data[40] == 1 || BlurEqual(built, zero)) {
        std::memset(blur, 0, 40);
        blur[40] = 1;
        return;
    }
    std::memcpy(blur, built, 40);
    blur[40] = 0;
}

// The refraction (53 bytes from 49): four doubles, then the floats at data +32 and +36 as doubles
// (FCVTL) and the float +40. Nil when the data is nil or all seven are 0.
//@re D DesignLibrary sub_195EBC6D4
void RefractionFromAnimatableData(const std::uint8_t* data, std::uint8_t* refraction) {
    bool any = false;
    for (std::size_t i = 0; i < 4; ++i) {
        any = any || !(Load<double>(data, 8 * i) == 0.0);
    }
    for (std::size_t i = 0; i < 3; ++i) {
        any = any || !(Load<float>(data, 32 + 4 * i) == 0.0f);
    }
    if (data[48] == 1 || !any) {
        std::memset(refraction, 0, 52);
        refraction[52] = 1;
        return;
    }
    std::memcpy(refraction, data, 32);
    Store<double>(refraction, 32, static_cast<double>(Load<float>(data, 32)));
    Store<double>(refraction, 40, static_cast<double>(Load<float>(data, 36)));
    Store<float>(refraction, 48, Load<float>(data, 40));
    refraction[52] = 0;
}

// The face (85 bytes from 81): the default face effects (once sub_195ED3888, flt_1EDA46304) with +0
// the data's float +0, +76 and +80 its floats +4 and +8 (+12 unused), and the YCC +4 from data +16.
// Nil when the data is nil, or +0, the YCC (sub_195ED7DB4) and +76, +80 all equal the default's.
//@re D DesignLibrary sub_195EBC76C
void FaceFromAnimatableData(const std::uint8_t* data, std::uint8_t* face) {
    if (data[80] != 1) {
        const std::uint8_t* standard = DefaultFaceEffects();
        alignas(8) std::uint8_t built[84];
        std::memcpy(built, standard, 84);
        std::memcpy(built, data, 4);
        std::memcpy(built + 76, data + 4, 8);
        YCCFromAnimatableData(built + 4, data + 16);
        const bool same = Load<float>(data, 0) == Load<float>(standard, 0) && YCCEqual(built + 4, standard + 4) &&
                          Load<float>(data, 4) == Load<float>(standard, 76) &&
                          Load<float>(data, 8) == Load<float>(standard, 80);
        if (!same) {
            std::memcpy(face, built, 84);
            face[84] = 0;
            return;
        }
    }
    std::memset(face, 0, 84);
    face[84] = 1;
}

// The edge bleed (106 bytes from 113): +0, +8, +16 the data's doubles +0, +8, +16 (+24 unused);
// +24, +28, +32 its floats +32, +36, +40; the YCC +36 from data +48; the Bool +105 its float +44
// above 0.5. Nil (byte +105 = 2) when the data is nil, or every double, the three floats and the
// YCC's floats are 0, the Bool is false and the YCC's three colours are nil.
//@re D DesignLibrary sub_195EBC954
void EdgeBleedFromAnimatableData(const std::uint8_t* data, std::uint8_t* edgeBleed) {
    if (data[112] != 1) {
        alignas(8) std::uint8_t built[106] = {};
        std::memcpy(built, data, 24);
        std::memcpy(built + 24, data + 32, 12);
        const float flag = Load<float>(data, 44);
        built[105] = flag > 0.5f ? 1 : 0;
        const bool numbers = !(Load<double>(data, 8) == 0.0) || !(Load<double>(data, 16) == 0.0) || flag > 0.5f;
        YCCFromAnimatableData(built + 36, data + 48);
        bool any = numbers || !(Load<double>(data, 0) == 0.0);
        for (std::size_t i = 0; i < 3; ++i) {
            any = any || !(Load<float>(data, 32 + 4 * i) == 0.0f) || !(Load<float>(built, 36 + 4 * i) == 0.0f);
        }
        if (any || built[64] != 1 || built[84] != 1 || built[104] != 1) {
            std::memcpy(edgeBleed, built, 106);
            return;
        }
    }
    std::memset(edgeBleed, 0, 104);
    edgeBleed[104] = 0;
    edgeBleed[105] = 2;
}

// The dark specular (57 bytes from 57): +0 the data's double +0, the three angles +8, +16, +24 from
// its +32, +40, +48 through Angle.animatableData, +32, +40, +48 its doubles +8, +16, +24. Nil when the
// data is nil or it equals (0, 0, 0, 0, 1, 0, 0) (sub_195ED8294).
//@re D DesignLibrary sub_195EBCB10
void DarkSpecularFromAnimatableData(const std::uint8_t* data, std::uint8_t* darkSpecular) {
    if (data[56] != 1) {
        alignas(8) std::uint8_t standard[56] = {};
        Store<double>(standard, 32, 1.0);
        alignas(8) std::uint8_t built[56];
        std::memcpy(built, standard, 56);
        std::memcpy(built, data, 8);
        std::memcpy(built + 32, data + 8, 24);
        Store<double>(built, 8, AngleWithAnimatableData(Load<double>(data, 32)));
        Store<double>(built, 16, AngleWithAnimatableData(Load<double>(data, 40)));
        Store<double>(built, 24, AngleWithAnimatableData(Load<double>(data, 48)));
        if (!DarkSpecularEqual(built, standard)) {
            std::memcpy(darkSpecular, built, 56);
            darkSpecular[56] = 0;
            return;
        }
    }
    std::memset(darkSpecular, 0, 56);
    darkSpecular[56] = 1;
}

// A lensing (49 bytes from 65): six floats from data +0, +4, +8, +16, +20, +24 (+12 and +28 unused),
// the angle +24 from the data's double +32 through Angle.animatableData (+40 unused), the four floats
// +32 from data +48. Nil when the data is nil or all equal 0 (sub_195ED89CC).
//@re D DesignLibrary sub_195EBCC28
void LensingFromAnimatableData(const std::uint8_t* data, std::uint8_t* lensing) {
    if (data[64] != 1) {
        alignas(8) std::uint8_t built[48] = {};
        std::memcpy(built, data, 12);
        std::memcpy(built + 12, data + 16, 12);
        Store<double>(built, 24, AngleWithAnimatableData(Load<double>(data, 32)));
        std::memcpy(built + 32, data + 48, 16);
        alignas(8) const std::uint8_t zero[48] = {};
        if (!LensingEqual(built, zero)) {
            std::memcpy(lensing, built, 48);
            lensing[48] = 0;
            return;
        }
    }
    std::memset(lensing, 0, 48);
    lensing[48] = 1;
}

// The Siri wave (348 bytes from 193). Nil data gives the nil Siri wave (sub_195ECF8F4).
//@re D DesignLibrary sub_195EBCD08
void SiriWaveFromAnimatableData(const std::uint8_t* data, std::uint8_t* siriWave, Seams& seams) {
    if (SiriWaveDataCase(data) == 1) {
        SiriWaveNil(siriWave);
        return;
    }
    seams.Hit("SiriWaveAnimatableData: a present Siri wave set from animatable data (sub_195EBCD08)");
    // SEAM SiriWaveAnimatableData: present data starts from the default Siri wave (once sub_195ED50A0 into
    // dword_1EB9F81B8, 348 bytes) and writes (0x195ebce14..0x195ebce44) +0 the data's float +0, +8 and +16
    // its floats +4, +8 as doubles, +24 its 8 bytes +16, +32 its float +24, +36 its float +32, +40 its
    // double +40, and the WaveParams.animatableData setter (0x195e8af88, TBL shuffles) at +48 from data +48;
    // the result is nil when it equals the default (SiriWave ==, 0x195ed8ac0, through SiriWaveEffect == with
    // retains). The default, the WaveParams setter and the equality are not ported; the Parameters' Siri
    // wave is left as it is.
}

// The contour gradient's neutral value (52 bytes, unk_1EDA462C0..dword_1EDA462F0 in __common): +0 the
// word 0, +4 and +20 Color.Resolved(.sRGB, 0, 0, 0, 1), +36 untouched (zero), +40 the double 0, +48 the
// float 0.
//@re D DesignLibrary sub_195ED687C
const std::uint8_t* ContourNeutral() {
    static const auto neutral = [] {
        struct Image {
            alignas(8) std::uint8_t Bytes[56];
        } image{};
        const ResolvedColor black = ResolvedSRGB(0.0f, 0.0f, 0.0f, 1.0f);
        Store<ResolvedColor>(image.Bytes, 4, black);
        Store<ResolvedColor>(image.Bytes, 20, black);
        return image;
    }();
    return neutral.Bytes;
}

// The contour gradient (53 bytes from 61): +0 the data's word +0, +4 and +20 the colours from its +16
// and +32 (Color.Resolved.animatableData, never nil here), +36 the neutral's word, +40 its double +48
// as it is, +48 its float +56. Nil when the data is nil, or +0 (compared as floats), both colours
// (Color.Resolved ==), the double (Angle ==) and the float equal the neutral value's.
//@re D DesignLibrary sub_195EBCEE4
void ContourFromAnimatableData(const std::uint8_t* data, std::uint8_t* contour) {
    if (data[60] != 1) {
        const std::uint8_t* neutral = ContourNeutral();
        alignas(8) std::uint8_t built[52];
        std::memcpy(built, neutral, 52);
        std::memcpy(built, data, 4);
        for (std::size_t i = 0; i < 2; ++i) {
            float values[4];
            std::memcpy(values, data + 16 + 16 * i, 16);
            float color[4];
            ColorFromAnimatableData(values, color, false);
            std::memcpy(built + 4 + 16 * i, color, 16);
        }
        std::memcpy(built + 40, data + 48, 8);
        std::memcpy(built + 48, data + 56, 4);
        float a[4];
        float b[4];
        float c[4];
        float d[4];
        std::memcpy(a, built + 4, 16);
        std::memcpy(b, neutral + 4, 16);
        std::memcpy(c, built + 20, 16);
        std::memcpy(d, neutral + 20, 16);
        const bool same = Load<float>(neutral, 0) == Load<float>(built, 0) && ColorResolvedEqual(a, b) &&
                          ColorResolvedEqual(c, d) && AngleEqual(Load<double>(built, 40), Load<double>(neutral, 40)) &&
                          Load<float>(built, 48) == Load<float>(neutral, 48);
        if (!same) {
            std::memcpy(contour, built, 52);
            contour[52] = 0;
            return;
        }
    }
    std::memset(contour, 0, 52);
    contour[52] = 1;
}

// Highlights.animatableData setter: the Highlights (269 bytes) from 288 data bytes. +0 the float +0,
// +8 the float +4 as a double; the first specular from data +16: +16, +40, +48 its doubles +16, +24,
// +32, +32 and +128 the angles from +48, +56, the YCC +56 from +64, +24 the float +128; the second from
// data +144 likewise into +136, +160, +168, +152, +248, the YCC +176, +144; +256..+268 the floats +272,
// +276, +280. Byte +268 is not written.
//@re D DesignLibrary DesignLibrary_GlassMaterialProvider_Parameters_Highlights_animatableData_setter
void HighlightsSetAnimatableData(std::uint8_t* highlights, const std::uint8_t* data) {
    Store<float>(highlights, 0, Load<float>(data, 0));
    Store<double>(highlights, 8, static_cast<double>(Load<float>(data, 4)));
    std::memcpy(highlights + 16, data + 16, 8);
    std::memcpy(highlights + 40, data + 24, 16);
    Store<double>(highlights, 32, AngleWithAnimatableData(Load<double>(data, 48)));
    Store<double>(highlights, 128, AngleWithAnimatableData(Load<double>(data, 56)));
    YCCFromAnimatableData(highlights + 56, data + 64);
    Store<float>(highlights, 24, Load<float>(data, 128));
    std::memcpy(highlights + 136, data + 144, 8);
    std::memcpy(highlights + 160, data + 152, 16);
    Store<double>(highlights, 152, AngleWithAnimatableData(Load<double>(data, 176)));
    Store<double>(highlights, 248, AngleWithAnimatableData(Load<double>(data, 184)));
    YCCFromAnimatableData(highlights + 176, data + 192);
    Store<float>(highlights, 144, Load<float>(data, 256));
    std::memcpy(highlights + 256, data + 272, 12);
}

// DimensionalityHighlights.animatableData setter: four speculars (Parameters stride 120, data stride
// 128): +0 the double +0, +24 and +32 the doubles +8 and +16, +16 and +112 the angles from +32 and +40,
// the YCC +40 from +48, +8 the float +112. Bytes +480..+483 are not written.
//@re D DesignLibrary DesignLibrary_GlassMaterialProvider_Parameters_DimensionalityHighlights_animatableData_setter
void DimensionalitySetAnimatableData(std::uint8_t* dimensionality, const std::uint8_t* data) {
    for (std::size_t k = 0; k < 4; ++k) {
        std::uint8_t* specular = dimensionality + 120 * k;
        const std::uint8_t* part = data + 128 * k;
        std::memcpy(specular, part, 8);
        std::memcpy(specular + 24, part + 8, 16);
        Store<double>(specular, 16, AngleWithAnimatableData(Load<double>(part, 32)));
        Store<double>(specular, 112, AngleWithAnimatableData(Load<double>(part, 40)));
        YCCFromAnimatableData(specular + 40, part + 48);
        Store<float>(specular, 8, Load<float>(part, 112));
    }
}

// DimensionalityHighlights == (484 bytes): per specular the double +0, the float +8, the angle +16,
// the doubles +24, +32, the YCC +40 (sub_195ED7DB4), the angle +112; then bit 0 of bytes +480..+483.
//@re D DesignLibrary sub_195ED833C
bool DimensionalityEqual(const std::uint8_t* lhs, const std::uint8_t* rhs) {
    for (std::size_t k = 0; k < 4; ++k) {
        const std::size_t b = 120 * k;
        if (Load<double>(lhs, b) != Load<double>(rhs, b) || Load<float>(lhs, b + 8) != Load<float>(rhs, b + 8)) {
            return false;
        }
        if (!AngleEqual(Load<double>(lhs, b + 16), Load<double>(rhs, b + 16)) ||
            Load<double>(lhs, b + 24) != Load<double>(rhs, b + 24) ||
            Load<double>(lhs, b + 32) != Load<double>(rhs, b + 32)) {
            return false;
        }
        if (!YCCEqual(lhs + b + 40, rhs + b + 40) || !AngleEqual(Load<double>(lhs, b + 112), Load<double>(rhs, b + 112))) {
            return false;
        }
    }
    for (std::size_t i = 480; i < 484; ++i) {
        if (((lhs[i] ^ rhs[i]) & 1) != 0) {
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------------------------
// The scale(by:) parts. f is the factor, s = Float(f) (FCVT).

// Shadow.AnimatableData.scale: eight doubles x f, the SIMD3 +64 and the floats +80..+128 and +128 x s.
//@re D DesignLibrary DesignLibrary_GlassMaterialProvider_Parameters_Shadow_AnimatableData_scale
void ShadowScale(std::uint8_t* shadow, double f) {
    const float s = static_cast<float>(f);
    MulDoubles(shadow, 0, 8, f);
    MulVector3(shadow, 64, s);
    MulFloats(shadow, 80, 12, s);
    MulFloats(shadow, 128, 1, s);
}

// EdgeBleed.AnimatableData.scale: doubles +0, +8, +16 x f (+24 written 0), the floats +32..+48 x s,
// the SIMD3 +48, the floats +64..+112 x s.
//@re D DesignLibrary DesignLibrary_GlassMaterialProvider_Parameters_EdgeBleed_AnimatableData_scale
void EdgeBleedScale(std::uint8_t* edgeBleed, double f) {
    const float s = static_cast<float>(f);
    MulDoubles(edgeBleed, 0, 2, f);
    MulDoublePadded(edgeBleed, 16, f);
    MulFloats(edgeBleed, 32, 4, s);
    MulVector3(edgeBleed, 48, s);
    MulFloats(edgeBleed, 64, 12, s);
}

// Highlights.Specular.AnimatableData.scale (116 bytes): doubles +0, +8, +16 x f (+24 written 0), +32,
// +40 x f, the SIMD3 +48, the floats +64..+112 and +112 x s.
//@re D DesignLibrary DesignLibrary_GlassMaterialProvider_Parameters_Highlights_Specular_AnimatableData_scale
void SpecularScale(std::uint8_t* specular, double f) {
    const float s = static_cast<float>(f);
    MulDoubles(specular, 0, 2, f);
    MulDoublePadded(specular, 16, f);
    MulDoubles(specular, 32, 2, f);
    MulVector3(specular, 48, s);
    MulFloats(specular, 64, 12, s);
    MulFloats(specular, 112, 1, s);
}

// Radiosity.AnimatableData.scale: four doubles x f.
//@re D DesignLibrary DesignLibrary_GlassMaterialProvider_Parameters_Radiosity_AnimatableData_scale
void RadiosityScale(std::uint8_t* radiosity, double f) {
    MulDoubles(radiosity, 0, 4, f);
}

// WaveParams.AnimatableData.scale: the floats +0..+104 and +112..+144 x s (+104..+112 untouched).
//@re D DesignLibrary DesignLibrary_MetalRendering_SiriWaveEffect_WaveParams_AnimatableData_scale
void WaveParamsScale(std::uint8_t* wave, double f) {
    const float s = static_cast<float>(f);
    MulFloats(wave, 0, 26, s);
    MulFloats(wave, 112, 8, s);
}

// SiriWaveEffect.AnimatableData.scale: the SIMD3 +0, the floats +16, +24, +28 x s, WaveParams at +32.
//@re D DesignLibrary _$s13DesignLibrary14MetalRenderingC14SiriWaveEffectV14AnimatableDataV5scale2byySd_tF
void SiriWaveEffectScale(std::uint8_t* effect, double f) {
    const float s = static_cast<float>(f);
    MulVector3(effect, 0, s);
    MulFloats(effect, 16, 1, s);
    MulFloats(effect, 24, 2, s);
    WaveParamsScale(effect + 32, f);
}

// ---------------------------------------------------------------------------------------------
// The += parts.

// The YCC's data (64 bytes): the SIMD3 +0, the floats +16..+64.
//@re D DesignLibrary sub_195ECE798
void YCCAdd(std::uint8_t* lhs, const std::uint8_t* rhs) {
    AddVector3(lhs, rhs, 0);
    AddFloats(lhs, rhs, 16, 12);
}

// The shadow's data, both present: eight doubles, the YCC +64, the float +128.
//@re D DesignLibrary sub_195ECEA10
void ShadowAdd(std::uint8_t* lhs, const std::uint8_t* rhs) {
    AddDoubles(lhs, rhs, 0, 8);
    YCCAdd(lhs + 64, rhs + 64);
    AddFloats(lhs, rhs, 128, 1);
}

// The face's data (81 bytes): lhs nil takes rhs (with its nil byte), rhs nil keeps lhs; otherwise the
// SIMD3 +0 and the YCC +16, nil byte 0.
//@re D DesignLibrary sub_195EC4094
void FaceAdd(std::uint8_t* lhs, const std::uint8_t* rhs) {
    if (lhs[80] == 1) {
        std::memcpy(lhs, rhs, 81);
        return;
    }
    if (rhs[80] == 1) {
        return;
    }
    AddVector3(lhs, rhs, 0);
    YCCAdd(lhs + 16, rhs + 16);
    lhs[80] = 0;
}

//@own: a specular's data (116 bytes) both present, as Apple adds it inline in sub_195ECE83C and sub_195EC3A14: doubles +0, +8, +16 (+24 written 0), +32, +40, the YCC +48, the float +112
void SpecularAdd(std::uint8_t* lhs, const std::uint8_t* rhs) {
    AddDoubles(lhs, rhs, 0, 2);
    AddDoublePadded(lhs, rhs, 16);
    AddDoubles(lhs, rhs, 32, 2);
    YCCAdd(lhs + 48, rhs + 48);
    AddFloats(lhs, rhs, 112, 1);
}

// The highlights' data (288 bytes), both present: the floats +0, +4, the speculars +16 and +144, the
// SIMD3 +272.
//@re D DesignLibrary sub_195ECE83C
void HighlightsAdd(std::uint8_t* lhs, const std::uint8_t* rhs) {
    AddFloats(lhs, rhs, 0, 2);
    SpecularAdd(lhs + 16, rhs + 16);
    SpecularAdd(lhs + 144, rhs + 144);
    AddVector3(lhs, rhs, 272);
}

// The dimensionality highlights' data (501 bytes): lhs nil takes rhs, rhs nil keeps lhs; otherwise the
// four speculars (stride 128) and the nil byte +500 = 0 (sub_195ECE4D8). Apple writes the bytes
// +116..+128 of each specular from an uninitialized stack slot; here they keep lhs.
//@re D DesignLibrary sub_195EC3A14
void DimensionalityAdd(std::uint8_t* lhs, const std::uint8_t* rhs) {
    if (DimensionalityDataCase(lhs) == 1) {
        std::memcpy(lhs, rhs, 501);
        return;
    }
    if (DimensionalityDataCase(rhs) == 1) {
        return;
    }
    for (std::size_t k = 0; k < 4; ++k) {
        SpecularAdd(lhs + 128 * k, rhs + 128 * k);
    }
    lhs[500] = 0;
}

// WaveParams' data, both present: the floats +0..+104 and +112..+144.
//@re D DesignLibrary sub_195E8C15C
void WaveParamsAdd(std::uint8_t* lhs, const std::uint8_t* rhs) {
    AddFloats(lhs, rhs, 0, 26);
    AddFloats(lhs, rhs, 112, 8);
}

// SiriWaveEffect.AnimatableData + (176 bytes): the SIMD3 +0, the float +16 and the floats +24, +28,
// WaveParams at +32. +20..+24 and WaveParams' +104..+112 are not written (Apple's result is a stack
// slot there); here they keep lhs.
//@re D DesignLibrary _$s13DesignLibrary14MetalRenderingC14SiriWaveEffectV14AnimatableDataV1poiyA2G_AGtFZ
void SiriWaveEffectAdd(std::uint8_t* lhs, const std::uint8_t* rhs) {
    AddVector3(lhs, rhs, 0);
    AddFloats(lhs, rhs, 16, 1);
    AddFloats(lhs, rhs, 24, 2);
    WaveParamsAdd(lhs + 32, rhs + 32);
}

// The Siri wave's data (193 bytes): lhs nil takes rhs, rhs nil keeps lhs; otherwise the floats +0, +4,
// +8, SiriWaveEffect + at +16, nil byte +192 = 0 (sub_195ECE4E0).
//@re D DesignLibrary sub_195EC3E58
void SiriWaveAdd(std::uint8_t* lhs, const std::uint8_t* rhs) {
    if (SiriWaveDataCase(lhs) == 1) {
        std::memcpy(lhs, rhs, 193);
        return;
    }
    if (SiriWaveDataCase(rhs) == 1) {
        return;
    }
    AddFloats(lhs, rhs, 0, 3);
    SiriWaveEffectAdd(lhs + 16, rhs + 16);
    lhs[192] = 0;
}

//@own: the += of a part with a plain nil byte, as Apple inlines it: lhs nil takes rhs's bytes [offset, offset + size) and its nil byte, rhs nil keeps lhs, otherwise add() and nil byte 0
template <typename Add>
void AddPart(std::uint8_t* lhs, const std::uint8_t* rhs, std::size_t offset, std::size_t size, std::size_t nil, Add add) {
    if (lhs[nil] == 1) {
        std::memcpy(lhs + offset, rhs + offset, size);
        lhs[nil] = rhs[nil];
        return;
    }
    if (rhs[nil] == 1) {
        return;
    }
    add();
    lhs[nil] = 0;
}

} // namespace

// ---------------------------------------------------------------------------------------------

// Parameters.animatableData setter: every section of the Parameters but the update rate (+8) and
// padding is written from the data, nil when its data is nil or when it equals the section's neutral
// value.
//@re D DesignLibrary DesignLibrary_GlassMaterialProvider_Parameters_animatableData_setter
void ParametersSetAnimatableData(Parameters& value, const ParametersAnimatable& data, Seams& seams) {
    std::uint8_t* p = value.Bytes;
    const std::uint8_t* d = data.Bytes;
    std::memcpy(p, d, 4);           // scale
    std::memcpy(p + 16, d + 4, 8);  // platter and content opacity
    ShadowFromAnimatableData(d + 16, p + 24);
    BlurFromAnimatableData(d + 160, p + 172);
    RefractionFromAnimatableData(d + 208, p + 216);
    FaceFromAnimatableData(d + 272, p + 272);
    EdgeBleedFromAnimatableData(d + 368, p + 360);

    // Tinting (+468): nil when the data is nil or its floats +500, +504, +508 are 0 (+496 not tested).
    if (d[512] == 1 || (Load<float>(d, 500) == 0.0f && Load<float>(d, 504) == 0.0f && Load<float>(d, 508) == 0.0f)) {
        std::memset(p + 468, 0, 16);
        p[484] = 1;
    } else {
        std::memcpy(p + 468, d + 496, 16);
        p[484] = 0;
    }

    // Highlights (+488, 269 bytes): set into the zero Highlights (its six colours nil, byte +268 = 0),
    // nil (sub_195E7D8D4) when the data is nil or the result equals the zero one (sub_195ED8068).
    {
        alignas(8) std::uint8_t zero[269] = {};
        for (const std::size_t nil : {84, 104, 124, 204, 224, 244}) {
            zero[nil] = 1;
        }
        alignas(8) std::uint8_t built[269];
        std::memcpy(built, zero, sizeof built);
        if (HighlightsDataCase(d + 528) == 1) {
            HighlightsNil(p + 488);
        } else {
            HighlightsSetAnimatableData(built, d + 528);
            if (HighlightsEqual(built, zero)) {
                HighlightsNil(p + 488);
            } else {
                std::memcpy(p + 488, built, 269);
            }
        }
    }

    // Blur fill (+760): the four floats, nil when the data is nil or all are 0.
    {
        bool any = false;
        for (std::size_t i = 0; i < 4; ++i) {
            any = any || !(Load<float>(d, 832 + 4 * i) == 0.0f);
        }
        if (d[848] == 1 || !any) {
            std::memset(p + 760, 0, 16);
            p[776] = 1;
        } else {
            std::memcpy(p + 760, d + 832, 16);
            p[776] = 0;
        }
    }

    // Ring shadow (+784): +784, +792, +800 the doubles +864, +872, +880; +808 the word +896 (zero-extended);
    // +816 the double +888. Nil when the data is nil or the four doubles and the float +896 (sign ignored)
    // are 0.
    {
        bool any = false;
        for (std::size_t i = 0; i < 4; ++i) {
            any = any || !(Load<double>(d, 864 + 8 * i) == 0.0);
        }
        any = any || (Load<std::uint32_t>(d, 896) & 0x7FFFFFFFu) != 0;
        if (d[900] == 1 || !any) {
            std::memset(p + 784, 0, 40);
            p[824] = 1;
        } else {
            std::memcpy(p + 784, d + 864, 24);
            Store<std::uint64_t>(p, 808, Load<std::uint32_t>(d, 896));
            std::memcpy(p + 816, d + 888, 8);
            p[824] = 0;
        }
    }

    DarkSpecularFromAnimatableData(d + 912, p + 832);

    // SDR adjustment (+992): +992 the floats +976, +980; +1000 the word +1000 (zero-extended); +1008 and
    // +1016 the floats +992, +996 as doubles. Nil when the data is nil or the floats +976, +980, +992,
    // +996, +1000 are 0 (+1004 unused).
    {
        bool any = false;
        for (const std::size_t at : {976, 980, 1000, 992, 996}) {
            any = any || !(Load<float>(d, at) == 0.0f);
        }
        if (d[1008] == 1 || !any) {
            std::memset(p + 992, 0, 32);
            p[1024] = 1;
        } else {
            std::memcpy(p + 992, d + 976, 8);
            Store<std::uint64_t>(p, 1000, Load<std::uint32_t>(d, 1000));
            Store<double>(p, 1008, static_cast<double>(Load<float>(d, 992)));
            Store<double>(p, 1016, static_cast<double>(Load<float>(d, 996)));
            p[1024] = 0;
        }
    }

    LensingFromAnimatableData(d + 1024, p + 1032);
    LensingFromAnimatableData(d + 1104, p + 1088);

    // Control content lensing (+1144) and control displacement (+1176): three doubles each, nil when the
    // data is nil or all are 0.
    for (const auto [from, to] : {std::pair<std::size_t, std::size_t>{1184, 1144}, {1232, 1176}}) {
        const bool any = !(Load<double>(d, from) == 0.0) || !(Load<double>(d, from + 8) == 0.0) ||
                         !(Load<double>(d, from + 16) == 0.0);
        if (d[from + 32] == 1 || !any) {
            std::memset(p + to, 0, 24);
            p[to + 24] = 1;
        } else {
            std::memcpy(p + to, d + from, 24);
            p[to + 24] = 0;
        }
    }

    // Contrast edge (+1208) and inner glow (+1232): +0 the floats +0, +4, +8 the float +8 as a double
    // (+12 unused). Nil when the data is nil or the three floats are 0.
    for (const auto [from, to] : {std::pair<std::size_t, std::size_t>{1280, 1208}, {1312, 1232}}) {
        const bool any = !(Load<float>(d, from) == 0.0f) || !(Load<float>(d, from + 4) == 0.0f) ||
                         !(Load<float>(d, from + 8) == 0.0f);
        if (d[from + 16] == 1 || !any) {
            std::memset(p + to, 0, 16);
            p[to + 16] = 1;
        } else {
            std::memcpy(p + to, d + from, 8);
            Store<double>(p, to + 8, static_cast<double>(Load<float>(d, from + 8)));
            p[to + 16] = 0;
        }
    }

    // Radiosity (+1256): four doubles, nil when the data is nil or all are 0.
    {
        bool any = false;
        for (std::size_t i = 0; i < 4; ++i) {
            any = any || !(Load<double>(d, 1344 + 8 * i) == 0.0);
        }
        if (d[1376] == 1 || !any) {
            std::memset(p + 1256, 0, 32);
            p[1288] = 1;
        } else {
            std::memcpy(p + 1256, d + 1344, 32);
            p[1288] = 0;
        }
    }

    // Intelligence (+896): +896 the float +1392, +900 the float +1408, +904, +912, +920 the floats +1396,
    // +1400, +1404 as doubles. Nil when the data is nil or the floats +1392..+1408 are 0 (+1408's sign
    // ignored).
    {
        bool any = false;
        for (std::size_t i = 0; i < 4; ++i) {
            any = any || !(Load<float>(d, 1392 + 4 * i) == 0.0f);
        }
        any = any || (Load<std::uint32_t>(d, 1408) & 0x7FFFFFFFu) != 0;
        if (d[1412] == 1 || !any) {
            std::memset(p + 896, 0, 32);
            p[928] = 1;
        } else {
            std::memcpy(p + 896, d + 1392, 4);
            std::memcpy(p + 900, d + 1408, 4);
            Store<double>(p, 904, static_cast<double>(Load<float>(d, 1396)));
            Store<double>(p, 912, static_cast<double>(Load<float>(d, 1400)));
            Store<double>(p, 920, static_cast<double>(Load<float>(d, 1404)));
            p[928] = 0;
        }
    }

    LensingFromAnimatableData(d + 1424, p + 936);

    // Siri wave (+1296, 348 bytes): built, the old value destroyed (sub_195ECF848: the optional's value
    // witness destroy, nothing in a byte image), and the built one moved in.
    SiriWaveFromAnimatableData(d + 1504, p + 1296, seams);

    // Dimensionality highlights (+1648, 484 bytes): set into the zero one (its twelve colours nil, bytes
    // +480..+483 = 1), nil (sub_195ECF8A8) when the data is nil or the result equals the zero one.
    {
        alignas(8) std::uint8_t zero[484] = {};
        for (std::size_t k = 0; k < 4; ++k) {
            zero[120 * k + 68] = 1;
            zero[120 * k + 88] = 1;
            zero[120 * k + 108] = 1;
        }
        Store<std::uint32_t>(zero, 480, 0x01010101u);
        if (DimensionalityDataCase(d + 1712) == 1) {
            DimensionalityNil(p + 1648);
        } else {
            alignas(8) std::uint8_t built[484];
            std::memcpy(built, zero, sizeof built);
            DimensionalitySetAnimatableData(built, d + 1712);
            if (DimensionalityEqual(built, zero)) {
                DimensionalityNil(p + 1648);
            } else {
                std::memcpy(p + 1648, built, 484);
            }
        }
    }

    ContourFromAnimatableData(d + 2224, p + 2136);
}

// Parameters.AnimatableData.scale(by:): each present part times the factor, a Float field by
// Float(factor) and a Double field by the factor; a nil part is left as it is (nil stays nil).
//@re D DesignLibrary DesignLibrary_GlassMaterialProvider_Parameters_AnimatableData_scale
void AnimatableDataScale(ParametersAnimatable& data, double f) {
    std::uint8_t* a = data.Bytes;
    const float s = static_cast<float>(f);
    MulFloats(a, 0, 3, s);
    if (ShadowDataCase(a + 16) != 1) {
        ShadowScale(a + 16, f);
    }
    if (a[200] != 1) {
        MulFloats(a, 160, 10, s);
    }
    if (a[256] != 1) {
        MulDoubles(a, 208, 4, f);
        MulVector3(a, 240, s);
    }
    if (a[352] != 1) {
        MulVector3(a, 272, s);
        MulVector3(a, 288, s);
        MulFloats(a, 304, 12, s);
    }
    if (a[480] != 1) {
        EdgeBleedScale(a + 368, f);
    }
    if (a[512] != 1) {
        MulFloats(a, 496, 4, s);
    }
    if (HighlightsDataCase(a + 528) != 1) {
        MulFloats(a, 528, 2, s);
        SpecularScale(a + 544, f);
        SpecularScale(a + 672, f);
        MulVector3(a, 800, s);
    }
    if (a[848] != 1) {
        MulFloats(a, 832, 4, s);
    }
    if (a[900] != 1) {
        MulDoubles(a, 864, 4, f);
        MulFloats(a, 896, 1, s);
    }
    if (a[968] != 1) {
        MulDoubles(a, 912, 7, f);
    }
    if (a[1008] != 1) {
        MulFloats(a, 976, 2, s);
        MulVector3(a, 992, s);
    }
    for (const std::size_t lensing : {1024, 1104}) {
        if (a[lensing + 64] != 1) {
            MulVector3(a, lensing, s);
            MulVector3(a, lensing + 16, s);
            MulDoubles(a, lensing + 32, 1, f);
            MulFloats(a, lensing + 48, 4, s);
        }
    }
    if (a[1216] != 1) {
        MulDoubles(a, 1184, 2, f);
        MulDoublePadded(a, 1200, f);
    }
    if (a[1264] != 1) {
        MulDoubles(a, 1232, 2, f);
        MulDoublePadded(a, 1248, f);
    }
    if (a[1296] != 1) {
        MulVector3(a, 1280, s);
    }
    if (a[1328] != 1) {
        MulVector3(a, 1312, s);
    }
    if (a[1376] != 1) {
        RadiosityScale(a + 1344, f);
    }
    if (a[1412] != 1) {
        MulFloats(a, 1392, 5, s);
    }
    if (a[1488] != 1) {
        MulVector3(a, 1424, s);
        MulVector3(a, 1440, s);
        MulDoubles(a, 1456, 1, f);
        MulFloats(a, 1472, 4, s);
    }
    if (SiriWaveDataCase(a + 1504) != 1) {
        MulFloats(a, 1504, 3, s);
        SiriWaveEffectScale(a + 1520, f);
    }
    if (DimensionalityDataCase(a + 1712) != 1) {
        for (std::size_t k = 0; k < 4; ++k) {
            SpecularScale(a + 1712 + 128 * k, f);
        }
    }
    if (a[2284] != 1) {
        MulFloats(a, 2224, 1, s);
        MulFloats(a, 2240, 8, s);
        MulDoubles(a, 2272, 1, f);
        MulFloats(a, 2280, 1, s);
    }
}

// AnimatableData += (AdditiveArithmetic [3]): per part, lhs nil takes rhs (its bytes and nil byte),
// rhs nil leaves lhs, both present add field by field in the stored type with nil byte 0.
//@re D DesignLibrary DesignLibrary_GlassMaterialProvider_Parameters_AnimatableData_AdditiveArithmetic_method3
void AnimatableDataAddAssign(ParametersAnimatable& sum, const ParametersAnimatable& other) {
    std::uint8_t* l = sum.Bytes;
    const std::uint8_t* r = other.Bytes;
    AddFloats(l, r, 0, 3);

    // Shadow (+16, 133 bytes): the case of each side; both present, sub_195ECEA10 and the nil byte
    // +148 = 0 (sub_195ECE4F0).
    if (ShadowDataCase(l + 16) == 1) {
        std::memcpy(l + 16, r + 16, 133);
    } else if (ShadowDataCase(r + 16) != 1) {
        ShadowAdd(l + 16, r + 16);
        l[148] = 0;
    }

    AddPart(l, r, 160, 40, 200, [&] { AddFloats(l, r, 160, 10); });
    AddPart(l, r, 208, 48, 256, [&] {
        AddDoubles(l, r, 208, 4);
        AddVector3(l, r, 240);
    });
    FaceAdd(l + 272, r + 272);
    AddPart(l, r, 368, 112, 480, [&] {
        AddDoubles(l, r, 368, 2);
        AddDoublePadded(l, r, 384);
        AddFloats(l, r, 400, 4);
        YCCAdd(l + 416, r + 416);
    });
    AddPart(l, r, 496, 16, 512, [&] { AddFloats(l, r, 496, 4); });

    // Highlights (+528, 289 bytes): both present, sub_195ECE83C and the nil byte +816 = 0 (sub_195ECE4E8).
    if (HighlightsDataCase(l + 528) == 1) {
        std::memcpy(l + 528, r + 528, 289);
    } else if (HighlightsDataCase(r + 528) != 1) {
        HighlightsAdd(l + 528, r + 528);
        l[816] = 0;
    }

    AddPart(l, r, 832, 16, 848, [&] { AddFloats(l, r, 832, 4); });
    AddPart(l, r, 864, 36, 900, [&] {
        AddDoubles(l, r, 864, 4);
        AddFloats(l, r, 896, 1);
    });
    AddPart(l, r, 912, 56, 968, [&] { AddDoubles(l, r, 912, 7); });
    AddPart(l, r, 976, 32, 1008, [&] {
        AddFloats(l, r, 976, 2);
        AddVector3(l, r, 992);
    });
    for (const std::size_t lensing : {1024, 1104}) {
        AddPart(l, r, lensing, 64, lensing + 64, [&] {
            AddVector3(l, r, lensing);
            AddVector3(l, r, lensing + 16);
            AddDoubles(l, r, lensing + 32, 1);
            AddFloats(l, r, lensing + 48, 4);
        });
    }
    for (const std::size_t part : {1184, 1232}) {
        AddPart(l, r, part, 32, part + 32, [&] {
            AddDoubles(l, r, part, 2);
            AddDoublePadded(l, r, part + 16);
        });
    }
    AddPart(l, r, 1280, 16, 1296, [&] { AddVector3(l, r, 1280); });
    AddPart(l, r, 1312, 16, 1328, [&] { AddVector3(l, r, 1312); });
    AddPart(l, r, 1344, 32, 1376, [&] { AddDoubles(l, r, 1344, 4); });
    AddPart(l, r, 1392, 20, 1412, [&] { AddFloats(l, r, 1392, 5); });
    AddPart(l, r, 1424, 64, 1488, [&] {
        AddVector3(l, r, 1424);
        AddVector3(l, r, 1440);
        AddDoubles(l, r, 1456, 1);
        AddFloats(l, r, 1472, 4);
    });
    SiriWaveAdd(l + 1504, r + 1504);
    DimensionalityAdd(l + 1712, r + 1712);
    AddPart(l, r, 2224, 60, 2284, [&] {
        AddFloats(l, r, 2224, 1);
        AddFloats(l, r, 2240, 8);
        AddDoubles(l, r, 2272, 1);
        AddFloats(l, r, 2280, 1);
    });
}

} // namespace Glassier::Material::Recipe
