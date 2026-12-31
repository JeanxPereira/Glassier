// GlassMaterialProvider.Parameters.animatableData (26B131): the 2285-byte AnimatableData the getter writes from the
// 2189-byte Parameters, the AnimatableData's zero, and SwiftUI's Color.Resolved.animatableData every colour goes
// through. Notes: DesignLibrary\ParametersAnimatable26B131.md, GlassMaterialAnimation26B131.md.
#include "RecipeInternal.h"

#include <Glassier/Material/GlassMix.h>

#include <cmath>

#pragma clang fp contract(off)

namespace Glassier::Material::Recipe {

namespace {

// Color.Resolved.legacyInterpolation (SwiftUICore once 0x19084f1a8) is true only for a program built against an SDK
// before Semantics.v6 (dyld_program_sdk_at_least); a current program takes the perceptual path.
constexpr bool LegacyInterpolation = false;

// Where the AnimatableData keeps its sections and their nil bytes (the getter's stores, 0x195ec248c..0x195ec270c).
constexpr std::size_t DataShadow = 16;                       // 133 bytes, nil at +132
constexpr std::size_t DataBlur = 160;                        // nil at +40
constexpr std::size_t DataRefraction = 208;                  // nil at +48
constexpr std::size_t DataFace = 272;                        // nil at +80
constexpr std::size_t DataEdgeBleed = 368;                   // nil at +112
constexpr std::size_t DataTinting = 496;                     // nil at +16
constexpr std::size_t DataHighlights = 528;                  // 289 bytes, nil at +288
constexpr std::size_t DataBlurFill = 832;                    // nil at +16
constexpr std::size_t DataRingShadow = 864;                  // nil at +36
constexpr std::size_t DataDarkSpecular = 912;                // nil at +56
constexpr std::size_t DataSDRAdjustment = 976;               // nil at +32
constexpr std::size_t DataContentLensing = 1024;             // nil at +64
constexpr std::size_t DataBackdropLensing = 1104;            // nil at +64
constexpr std::size_t DataControlContentLensing = 1184;      // nil at +32
constexpr std::size_t DataControlDisplacement = 1232;        // nil at +32
constexpr std::size_t DataContrastEdge = 1280;               // nil at +16
constexpr std::size_t DataInnerGlow = 1312;                  // nil at +16
constexpr std::size_t DataRadiosity = 1344;                  // nil at +32
constexpr std::size_t DataIntelligence = 1392;               // nil at +20
constexpr std::size_t DataBackgroundAberrationLensing = 1424; // nil at +64
constexpr std::size_t DataSiriWave = 1504;                   // 193 bytes, nil at +192
constexpr std::size_t DataDimensionality = 1712;             // 501 bytes, nil at +500
constexpr std::size_t DataContourGradient = 2224;            // nil at +60
constexpr std::size_t DataSize = 2285;

//@re D DesignLibrary sub_195ECB9A0
void ClearColorAnimatableData(float* out4) {
    // The once behind xmmword_1EDA45880: Color.Resolved(colorSpace: .sRGB, red: 0, green: 0, blue: 0, opacity: 0)
    // (the sRGB transfer leaves 0 at 0; judged, the once stores 16 zero bytes), then its animatable data.
    const float clear[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    ColorResolvedAnimatableData(clear, out4);
}

//@own: the Color.Resolved (four floats) at `color` through Color.Resolved.animatableData, stored as four floats
void ColorData(const std::uint8_t* color, std::uint8_t* out) {
    float rgba[4];
    std::memcpy(rgba, color, sizeof rgba);
    float result[4];
    ColorResolvedAnimatableData(rgba, result);
    std::memcpy(out, result, sizeof result);
}

//@own: a colour whose nil byte is 1 takes the clear colour's data (sub_195ECB9A0), else its own
void OptionalColorData(const std::uint8_t* color, std::uint8_t nil, std::uint8_t* out) {
    if (nil == 1) {
        float result[4];
        ClearColorAnimatableData(result);
        std::memcpy(out, result, sizeof result);
        return;
    }
    ColorData(color, out);
}

// The YCC (69 bytes: floats +0, +4, +8; optional colours +12, +32, +52 with nil bytes +28, +48, +68) into 64 bytes:
// the three floats and 0, then each colour's data.
//@re D DesignLibrary sub_195EC4EBC
void YCCAnimatableData(const std::uint8_t* ycc, std::uint8_t* out) {
    OptionalColorData(ycc + 12, ycc[28], out + 16);
    OptionalColorData(ycc + 32, ycc[48], out + 32);
    OptionalColorData(ycc + 52, ycc[68], out + 48);
    Store<std::uint32_t>(out, 0, Load<std::uint32_t>(ycc, 0));
    Store<std::uint32_t>(out, 4, Load<std::uint32_t>(ycc, 4));
    Store<std::uint32_t>(out, 8, Load<std::uint32_t>(ycc, 8));
    Store<std::uint32_t>(out, 12, 0);
}

// The shadow's data nil: 132 zero bytes, the nil byte +132 set.
//@re D DesignLibrary sub_195ECF718
void ShadowDataNil(std::uint8_t* shadow) {
    std::memset(shadow, 0, 132);
    shadow[132] = 1;
}

//@re D DesignLibrary sub_195ECE4F0
void ShadowDataPresent(std::uint8_t* shadow) {
    shadow[132] = 0;
}

// The highlights' data nil: 288 zero bytes, the nil byte +288 set.
//@re D DesignLibrary sub_195ECF73C
void HighlightsDataNil(std::uint8_t* highlights) {
    std::memset(highlights, 0, 288);
    highlights[288] = 1;
}

//@re D DesignLibrary sub_195ECE4E8
void HighlightsDataPresent(std::uint8_t* highlights) {
    highlights[288] = 0;
}

// The Siri wave's data nil: 192 zero bytes, the nil byte +192 set.
//@re D DesignLibrary sub_195ECF770
void SiriWaveDataNil(std::uint8_t* siriWave) {
    std::memset(siriWave, 0, 192);
    siriWave[192] = 1;
}

//@re D DesignLibrary sub_195ECE4E0
void SiriWaveDataPresent(std::uint8_t* siriWave) {
    siriWave[192] = 0;
}

// The dimensionality highlights' data nil: 500 zero bytes, the nil byte +500 set.
//@re D DesignLibrary sub_195ECF798
void DimensionalityDataNil(std::uint8_t* dimensionality) {
    std::memset(dimensionality, 0, 500);
    dimensionality[500] = 1;
}

//@re D DesignLibrary sub_195ECE4D8
void DimensionalityDataPresent(std::uint8_t* dimensionality) {
    dimensionality[500] = 0;
}

// The Siri wave's case: from the count at +328 (1 for nil, SiriWaveNil); 0 when it is 0 or does not fit 32 bits.
//@re D DesignLibrary sub_195EB5318
std::uint32_t SiriWaveCase(const std::uint8_t* siriWave) {
    const std::uint64_t count = Load<std::uint64_t>(siriWave, 328);
    std::int32_t low = -1;
    if (count < 0xFFFFFFFFu) {
        low = static_cast<std::int32_t>(static_cast<std::uint32_t>(count));
    }
    std::int32_t value = static_cast<std::int32_t>(static_cast<std::uint32_t>(low) - 1u);
    if (value <= -1) {
        value = -1;
    }
    return static_cast<std::uint32_t>(value) + 1u;
}

// The dimensionality highlights' case: 0 for a value (byte +480 below 2), else the byte less one (2 is nil).
//@re D DesignLibrary sub_195EB52FC
std::uint32_t DimensionalityCase(const std::uint8_t* dimensionality) {
    const std::uint32_t tag = dimensionality[480];
    if (tag >= 2) {
        return ((tag + 0x7FFFFFFEu) & 0x7FFFFFFFu) + 1u;
    }
    return 0;
}

// The face (84 bytes: a float, the YCC at +4, floats +76, +80) into 80 bytes: [+0, +76, +80, 0], [+4, +8, +12, 0],
// then the YCC's three colours (+16, +36, +56; nil bytes +32, +52, +72).
//@re D DesignLibrary sub_195EC2744
void FaceAnimatableData(const std::uint8_t* face, std::uint8_t* out) {
    OptionalColorData(face + 16, face[32], out + 32);
    OptionalColorData(face + 36, face[52], out + 48);
    OptionalColorData(face + 56, face[72], out + 64);
    Store<std::uint32_t>(out, 0, Load<std::uint32_t>(face, 0));
    Store<std::uint32_t>(out, 4, Load<std::uint32_t>(face, 76));
    Store<std::uint32_t>(out, 8, Load<std::uint32_t>(face, 80));
    Store<std::uint32_t>(out, 12, 0);
    Store<std::uint32_t>(out, 16, Load<std::uint32_t>(face, 4));
    Store<std::uint32_t>(out, 20, Load<std::uint32_t>(face, 8));
    Store<std::uint32_t>(out, 24, Load<std::uint32_t>(face, 12));
    Store<std::uint32_t>(out, 28, 0);
}

// The highlights (269 bytes) into 288: the double +8 as Float, the angles as their animatable data, each YCC through
// sub_195EC4EBC. Apple's code does not write +8..+15, +132..+143, +260..+271 (left as they are).
//@re D DesignLibrary sub_195EC2928
void HighlightsAnimatableData(const std::uint8_t* highlights, std::uint8_t* out) {
    Store<std::uint32_t>(out, 0, Load<std::uint32_t>(highlights, 0));
    Store<float>(out, 4, static_cast<float>(Load<double>(highlights, 8)));
    Store<std::uint64_t>(out, 16, Load<std::uint64_t>(highlights, 16));
    Store<std::uint64_t>(out, 24, Load<std::uint64_t>(highlights, 40));
    Store<std::uint64_t>(out, 32, Load<std::uint64_t>(highlights, 48));
    Store<std::uint64_t>(out, 40, 0);
    Store<double>(out, 48, AngleAnimatableData(Load<double>(highlights, 32)));
    Store<double>(out, 56, AngleAnimatableData(Load<double>(highlights, 128)));
    YCCAnimatableData(highlights + 56, out + 64);
    Store<std::uint32_t>(out, 128, Load<std::uint32_t>(highlights, 24));
    Store<std::uint64_t>(out, 144, Load<std::uint64_t>(highlights, 136));
    Store<std::uint64_t>(out, 152, Load<std::uint64_t>(highlights, 160));
    Store<std::uint64_t>(out, 160, Load<std::uint64_t>(highlights, 168));
    Store<std::uint64_t>(out, 168, 0);
    Store<double>(out, 176, AngleAnimatableData(Load<double>(highlights, 152)));
    Store<double>(out, 184, AngleAnimatableData(Load<double>(highlights, 248)));
    YCCAnimatableData(highlights + 176, out + 192);
    Store<std::uint32_t>(out, 256, Load<std::uint32_t>(highlights, 144));
    Store<std::uint64_t>(out, 272, Load<std::uint64_t>(highlights, 256));
    Store<std::uint32_t>(out, 280, Load<std::uint32_t>(highlights, 264));
    Store<std::uint32_t>(out, 284, 0);
}

// The Siri wave's words from +48 (136 bytes, word i at +4i) into 144 bytes, moved as Apple's shuffles move them;
// Apple's code does not write +104..+111.
//@re D DesignLibrary sub_195E8AF24
void SiriWaveTailAnimatableData(const std::uint8_t* tail, std::uint8_t* out) {
    const auto word = [tail](std::size_t index) { return Load<std::uint32_t>(tail, 4 * index); };
    const std::size_t order[] = {5, 7, 8, 11, 0, 1, 2, 3, 12, 13, 6, 4, 24, 29, 30, 31, 14, 15, 32, 33, 25, 26, 27, 28, 9, 10};
    std::size_t at = 0;
    for (const std::size_t index : order) {
        Store<std::uint32_t>(out, at, word(index));
        at += 4;
    }
    for (std::size_t index = 16; index < 24; ++index) {
        Store<std::uint32_t>(out, 112 + 4 * (index - 16), word(index));
    }
}

// The dimensionality highlights (484 bytes: four parts of 120 bytes) into 500: per part, out +0 = [+0, +24], +16 =
// [+32, 0], +32 = the angles +16 and +112 as animatable data, +48 = the YCC at +40 (sub_195EC4EBC), +112 = the word
// at +8. Apple's code does not write +116..+127 of the first three parts.
//@re D DesignLibrary sub_195EC2B58
void DimensionalityAnimatableData(const std::uint8_t* dimensionality, std::uint8_t* out) {
    for (std::size_t part = 0; part < 4; ++part) {
        const std::uint8_t* from = dimensionality + 120 * part;
        std::uint8_t* to = out + 128 * part;
        Store<std::uint64_t>(to, 0, Load<std::uint64_t>(from, 0));
        Store<std::uint64_t>(to, 8, Load<std::uint64_t>(from, 24));
        Store<std::uint64_t>(to, 16, Load<std::uint64_t>(from, 32));
        Store<std::uint64_t>(to, 24, 0);
        Store<double>(to, 32, AngleAnimatableData(Load<double>(from, 16)));
        Store<double>(to, 40, AngleAnimatableData(Load<double>(from, 112)));
        YCCAnimatableData(from + 40, to + 48);
        Store<std::uint32_t>(to, 112, Load<std::uint32_t>(from, 8));
    }
}

// A lensing (48 bytes: six floats, an angle at +24, four floats; nil byte +48) into 64 bytes: [+0, +4, +8, 0],
// [+12, +16, +20, 0], the angle's animatable data, 0, +32..+47; zeros when nil.
//@own: the getter's inline part, written alike for the content, backdrop and background aberration lensings
void LensingData(const std::uint8_t* lensing, std::uint8_t* out) {
    if (lensing[48] == 1) {
        std::memset(out, 0, 64);
        out[64] = 1;
        return;
    }
    Store<std::uint32_t>(out, 0, Load<std::uint32_t>(lensing, 0));
    Store<std::uint32_t>(out, 4, Load<std::uint32_t>(lensing, 4));
    Store<std::uint32_t>(out, 8, Load<std::uint32_t>(lensing, 8));
    Store<std::uint32_t>(out, 12, 0);
    Store<std::uint32_t>(out, 16, Load<std::uint32_t>(lensing, 12));
    Store<std::uint32_t>(out, 20, Load<std::uint32_t>(lensing, 16));
    Store<std::uint32_t>(out, 24, Load<std::uint32_t>(lensing, 20));
    Store<std::uint32_t>(out, 28, 0);
    Store<double>(out, 32, AngleAnimatableData(Load<double>(lensing, 24)));
    Store<std::uint64_t>(out, 40, 0);
    std::memcpy(out + 48, lensing + 32, 16);
    out[64] = 0;
}

//@own: the getter's inline masking: `size` bytes copied, or zeros when the nil byte is 1; then the nil byte
void MaskedCopy(const std::uint8_t* from, std::size_t size, std::uint8_t nil, std::uint8_t* out) {
    if (nil == 1) {
        std::memset(out, 0, size);
    } else {
        std::memcpy(out, from, size);
    }
    out[size] = nil == 1 ? 1 : 0;
}

// libsystem_m's powf tables (26B131): 128 pairs (1/c, 128 log2(c)) at 0x2ce019710, the log polynomial at
// 0x2ce0196f0; 128 words of 2^(i/128) less (i << 45) at 0x2ce018ac0, the exp polynomial at 0x2ce018ab0.
constexpr std::uint64_t PowLogTable[256] = {
    0x3ff6c16c16c16c17, 0xc05042bd4b9a7c99, 0x3ff6a13cd1537290, 0xc050014332be0033,
    0x3ff6816816816817, 0xc04f804ae8d0cd02, 0x3ff661ec6a5122f9, 0xc04efec61b011f85,
    0x3ff642c8590b2164, 0xc04e7df5fe538ab3, 0x3ff623fa77016240, 0xc04dfdd89d586e2b,
    0x3ff6058160581606, 0xc04d7e6c0abc3579, 0x3ff5e75bb8d015e7, 0xc04cffae611ad12b,
    0x3ff5c9882b931057, 0xc04c819dc2d45fe4, 0x3ff5ac056b015ac0, 0xc04c043859e2fdb3,
    0x3ff58ed2308158ed, 0xc04b877c57b1b070, 0x3ff571ed3c506b3a, 0xc04b0b67f4f46810,
    0x3ff5555555555555, 0xc04a8ff971810a5e, 0x3ff5390948f40feb, 0xc04a152f142981b4,
    0x3ff51d07eae2f815, 0xc0499b072a96c6b2, 0x3ff5015015015015, 0xc04921800924dd3b,
    0x3ff4e5e0a72f0539, 0xc048a8980abfbd32, 0x3ff4cab88725af6e, 0xc048304d90c11fd3,
    0x3ff4afd6a052bf5b, 0xc047b89f02cf2aad, 0x3ff49539e3b2d067, 0xc047418acebbf18f,
    0x3ff47ae147ae147b, 0xc046cb0f6865c8ea, 0x3ff460cbc7f5cf9a, 0xc046552b49986277,
    0x3ff446f86562d9fb, 0xc045dfdcf1eeae0e, 0x3ff42d6625d51f87, 0xc0456b22e6b578e5,
    0x3ff4141414141414, 0xc044f6fbb2cec598, 0x3ff3fb013fb013fb, 0xc0448365e695d797,
    0x3ff3e22cbce4a902, 0xc044106017c3eca3, 0x3ff3c995a47babe7, 0xc0439de8e1559f6f,
    0x3ff3b13b13b13b14, 0xc0432bfee370ee68, 0x3ff3991c2c187f63, 0xc042baa0c34be1ec,
    0x3ff3813813813814, 0xc04249cd2b13cd6c, 0x3ff3698df3de0748, 0xc041d982c9d52708,
    0x3ff3521cfb2b78c1, 0xc04169c05363f158, 0x3ff33ae45b57bcb2, 0xc040fa848044b351,
    0x3ff323e34a2b10bf, 0xc0408bce0d95fa38, 0x3ff30d190130d190, 0xc0401d9bbcfa61d4,
    0x3ff2f684bda12f68, 0xc03f5fd8a9063e35, 0x3ff2e025c04b8097, 0xc03e857d3d361368,
    0x3ff2c9fb4d812ca0, 0xc03dac22d3e441d3, 0x3ff2b404ad012b40, 0xc03cd3c712d31109,
    0x3ff29e4129e4129e, 0xc03bfc67a7fff4cc, 0x3ff288b01288b013, 0xc03b2602497d5346,
    0x3ff27350b8812735, 0xc03a5094b54d2828, 0x3ff25e22708092f1, 0xc0397c1cb13c7ec1,
    0x3ff2492492492492, 0xc038a8980abfbd32, 0x3ff23456789abcdf, 0xc037d60496cfbb4c,
    0x3ff21fb78121fb78, 0xc037046031c79f85, 0x3ff20b470c67c0d9, 0xc03633a8bf437ce1,
    0x3ff1f7047dc11f70, 0xc03563dc29ffacb2, 0x3ff1e2ef3b3fb874, 0xc03494f863b8df35,
    0x3ff1cf06ada2811d, 0xc033c6fb650cde51, 0x3ff1bb4a4046ed29, 0xc032f9e32d5bfdd1,
    0x3ff1a7b9611a7b96, 0xc0322dadc2ab3497, 0x3ff19453808ca29c, 0xc03162593186da70,
    0x3ff1811811811812, 0xc03097e38ce60649, 0x3ff16e0689427379, 0xc02f9c95dc1d1165,
    0x3ff15b1e5f75270d, 0xc02e0b1ae8f2fd56, 0x3ff1485f0e0acd3b, 0xc02c7b528b70f1c5,
    0x3ff135c81135c811, 0xc02aed391ab6674e, 0x3ff12358e75d3033, 0xc02960caf9abb7ca,
    0x3ff1111111111111, 0xc027d60496cfbb4c, 0x3ff0fef010fef011, 0xc0264ce26c067157,
    0x3ff0ecf56be69c90, 0xc024c560fe68af88, 0x3ff0db20a88f4696, 0xc0233f7cde14cf5a,
    0x3ff0c9714fbcda3b, 0xc021bb32a600549d, 0x3ff0b7e6ec259dc8, 0xc020387efbca869e,
    0x3ff0a6810a6810a7, 0xc01d6ebd1f1febfe, 0x3ff0953f39010954, 0xc01a6f9c377dd31b,
    0x3ff0842108421084, 0xc0177394c9d958d5, 0x3ff073260a47f7c6, 0xc0147aa07357704f,
    0x3ff0624dd2f1a9fc, 0xc01184b8e4c56af8, 0x3ff05197f7d73404, 0xc00d23afc49139f9,
    0x3ff0410410410410, 0xc00743ee861f3556, 0x3ff03091b51f5e1a, 0xc0016a21e20a0a45,
    0x3ff0204081020408, 0xbff72c7ba20f7327, 0x3ff0101010101010, 0xbfe720d9c06a835f,
    0x3ff0000000000000, 0x0000000000000000, 0x3fefc07f01fc07f0, 0x3ff6fe50b6ef0851,
    0x3fef81f81f81f820, 0x4006e79685c2d22a, 0x3fef44659e4a4271, 0x40111cd1d5133413,
    0x3fef07c1f07c1f08, 0x4016bad3758efd87, 0x3feecc07b301ecc0, 0x401c4dfab90aab5f,
    0x3fee9131abf0b767, 0x4020eb389fa29f9b, 0x3fee573ac901e574, 0x4023aa2fdd27f1c3,
    0x3fee1e1e1e1e1e1e, 0x402663f6fac91316, 0x3fede5d6e3f8868a, 0x402918a16e46335b,
    0x3fedae6076b981db, 0x402bc84240adabba, 0x3fed77b654b82c34, 0x402e72ec117fa5b2,
    0x3fed41d41d41d41d, 0x40308c588cda79e4, 0x3fed0cb58f6ec074, 0x4031dcd197552b7b,
    0x3fecd85689039b0b, 0x40332ae9e278ae1a, 0x3feca4b3055ee191, 0x403476a9f983f74d,
    0x3fec71c71c71c71c, 0x4035c01a39fbd688, 0x3fec3f8f01c3f8f0, 0x40370742d4ef027f,
    0x3fec0e070381c0e0, 0x40384c2bd02f03b3, 0x3febdd2b899406f7, 0x40398edd077e70df,
    0x3febacf914c1bad0, 0x403acf5e2db4ec94, 0x3feb7d6c3dda338b, 0x403c0db6cdd94dee,
    0x3feb4e81b4e81b4f, 0x403d49ee4c325970, 0x3feb2036406c80d9, 0x403e840be74e6a4d,
    0x3feaf286bca1af28, 0x403fbc16b902680a, 0x3feac5701ac5701b, 0x4040790adbb03009,
    0x3fea98ef606a63be, 0x40411307dad30b76, 0x3fea6d01a6d01a6d, 0x4041ac05b291f070,
    0x3fea41a41a41a41a, 0x40424407ab0e073a, 0x3fea16d3f97a4b02, 0x4042db10fc4d9aaf,
    0x3fe9ec8e951033d9, 0x40437124cea4cded, 0x3fe9c2d14ee4a102, 0x404406463b1b0449,
    0x3fe999999999999a, 0x40449a784bcd1b8b, 0x3fe970e4f80cb872, 0x40452dbdfc4c96b3,
    0x3fe948b0fcd6e9e0, 0x4045c01a39fbd688, 0x3fe920fb49d0e229, 0x4046518fe4677ba7,
    0x3fe8f9c18f9c18fa, 0x4046e221cd9d0cde, 0x3fe8d3018d3018d3, 0x404771d2ba7efb3c,
    0x3fe8acb90f6bf3aa, 0x404800a563161c54, 0x3fe886e5f0abb04a, 0x40488e9c72e0b226,
    0x3fe8618618618618, 0x40491bba891f1709, 0x3fe83c977ab2bedd, 0x4049a802391e232f,
    0x3fe8181818181818, 0x404a33760a7f6051, 0x3fe7f405fd017f40, 0x404abe18797f1f49,
    0x3fe7d05f417d05f4, 0x404b47ebf73882a1, 0x3fe7ad2208e0ecc3, 0x404bd0f2e9e79031,
    0x3fe78a4c8178a4c8, 0x404c592fad295b56, 0x3fe767dce434a9b1, 0x404ce0a4923a587d,
    0x3fe745d1745d1746, 0x404d6753e032ea0f, 0x3fe724287f46debc, 0x404ded3fd442364c,
    0x3fe702e05c0b8170, 0x404e726aa1e754d2, 0x3fe6e1f76b4337c7, 0x404ef6d67328e220,
};
constexpr std::uint64_t PowExpTable[128] = {
    0x3ff0000000000000, 0x3feff63da9fb3335, 0x3fefec9a3e778061, 0x3fefe315e86e7f85,
    0x3fefd9b0d3158574, 0x3fefd06b29ddf6de, 0x3fefc74518759bc8, 0x3fefbe3ecac6f383,
    0x3fefb5586cf9890f, 0x3fefac922b7247f7, 0x3fefa3ec32d3d1a2, 0x3fef9b66affed31b,
    0x3fef9301d0125b51, 0x3fef8abdc06c31cc, 0x3fef829aaea92de0, 0x3fef7a98c8a58e51,
    0x3fef72b83c7d517b, 0x3fef6af9388c8dea, 0x3fef635beb6fcb75, 0x3fef5be084045cd4,
    0x3fef54873168b9aa, 0x3fef4d5022fcd91d, 0x3fef463b88628cd6, 0x3fef3f49917ddc96,
    0x3fef387a6e756238, 0x3fef31ce4fb2a63f, 0x3fef2b4565e27cdd, 0x3fef24dfe1f56381,
    0x3fef1e9df51fdee1, 0x3fef187fd0dad990, 0x3fef1285a6e4030b, 0x3fef0cafa93e2f56,
    0x3fef06fe0a31b715, 0x3fef0170fc4cd831, 0x3feefc08b26416ff, 0x3feef6c55f929ff1,
    0x3feef1a7373aa9cb, 0x3feeecae6d05d866, 0x3feee7db34e59ff7, 0x3feee32dc313a8e5,
    0x3feedea64c123422, 0x3feeda4504ac801c, 0x3feed60a21f72e2a, 0x3feed1f5d950a897,
    0x3feece086061892d, 0x3feeca41ed1d0057, 0x3feec6a2b5c13cd0, 0x3feec32af0d7d3de,
    0x3feebfdad5362a27, 0x3feebcb299fddd0d, 0x3feeb9b2769d2ca7, 0x3feeb6daa2cf6642,
    0x3feeb42b569d4f82, 0x3feeb1a4ca5d920f, 0x3feeaf4736b527da, 0x3feead12d497c7fd,
    0x3feeab07dd485429, 0x3feea9268a5946b7, 0x3feea76f15ad2148, 0x3feea5e1b976dc09,
    0x3feea47eb03a5585, 0x3feea34634ccc320, 0x3feea23882552225, 0x3feea155d44ca973,
    0x3feea09e667f3bcd, 0x3feea012750bdabf, 0x3fee9fb23c651a2f, 0x3fee9f7df9519484,
    0x3fee9f75e8ec5f74, 0x3fee9f9a48a58174, 0x3fee9feb564267c9, 0x3feea0694fde5d3f,
    0x3feea11473eb0187, 0x3feea1ed0130c132, 0x3feea2f336cf4e62, 0x3feea427543e1a12,
    0x3feea589994cce13, 0x3feea71a4623c7ad, 0x3feea8d99b4492ed, 0x3feeaac7d98a6699,
    0x3feeace5422aa0db, 0x3feeaf3216b5448c, 0x3feeb1ae99157736, 0x3feeb45b0b91ffc6,
    0x3feeb737b0cdc5e5, 0x3feeba44cbc8520f, 0x3feebd829fde4e50, 0x3feec0f170ca07ba,
    0x3feec49182a3f090, 0x3feec86319e32323, 0x3feecc667b5de565, 0x3feed09bec4a2d33,
    0x3feed503b23e255d, 0x3feed99e1330b358, 0x3feede6b5579fdbf, 0x3feee36bbfd3f37a,
    0x3feee89f995ad3ad, 0x3feeee07298db666, 0x3feef3a2b84f15fb, 0x3feef9728de5593a,
    0x3feeff76f2fb5e47, 0x3fef05b030a1064a, 0x3fef0c1e904bc1d2, 0x3fef12c25bd71e09,
    0x3fef199bdd85529c, 0x3fef20ab5fffd07a, 0x3fef27f12e57d14b, 0x3fef2f6d9406e7b5,
    0x3fef3720dcef9069, 0x3fef3f0b555dc3fa, 0x3fef472d4a07897c, 0x3fef4f87080d89f2,
    0x3fef5818dcfba487, 0x3fef60e316c98398, 0x3fef69e603db3285, 0x3fef7321f301b460,
    0x3fef7c97337b9b5f, 0x3fef864614f5a129, 0x3fef902ee78b3ff6, 0x3fef9a51fbc74c83,
    0x3fefa4afa2a490da, 0x3fefaf482d8e67f1, 0x3fefba1bee615a27, 0x3fefc52b376bba97,
    0x3fefd0765b6e4540, 0x3fefdbfdad9cbe14, 0x3fefe7c1819e90d8, 0x3feff3c22b8f71f1,
};
constexpr std::uint64_t PowLogPolynomial[4] = {0xc0471559dca827eb, 0x404ec71c53b3b1e8, 0xc05715476529654c,
                                               0x40671547652aef42};
constexpr std::uint64_t PowExpPolynomial[2] = {0x3eeebfbdff30d656, 0x3f762e4453e10dae};

//@own: a double from its bits
double DoubleFromBits(std::uint64_t bits) {
    double value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

//@own: a float from its bits
float FloatFromBits(std::uint32_t bits) {
    float value;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

//@own: a float's bits
std::uint32_t FloatBits(float value) {
    std::uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

// powf's test of y (its magnitude's bits, at least 1.0): capped at 2^24, FRINTZ equal means an integer, FCVTZS's low
// bit odd. 0: not an integer; 1: even; 2: odd.
//@own: the test powf writes twice inline (0x2cdfed058..0x2cdfed078, 0x2cdfed0c4..0x2cdfed0e4)
int PowIntegerKind(std::uint32_t magnitude) {
    const float capped = FloatFromBits(magnitude <= 0x4b800000u ? magnitude : 0x4b800000u);
    if (std::trunc(capped) != capped) {
        return 0;
    }
    return (static_cast<std::int32_t>(capped) & 1) != 0 ? 2 : 1;
}

// powf for x zero or infinite (0x2cdfed0b4): |x|, or x itself for an odd integer y; inverted for a negative y.
//@own: a tail of powf's own code, written once here for its two entries
float PowZeroOrInfinite(float x, std::uint32_t iy) {
    const std::uint32_t magnitude = iy & 0x7fffffffu;
    float result = x;
    if (magnitude < 0x3f800000u || PowIntegerKind(magnitude) != 2) {
        result = std::fabs(result);
    }
    if ((iy >> 31) != 0) {
        result = 1.0f / result;
    }
    return result;
}

} // namespace

// libsystem_m's powf (0x2cdfecee0, reached from SwiftUICore's j__powf through _powf_ptr 0x1e2108b50; read from the
// cache's bytes): log2 of x from a 128-entry table and a cubic, scaled by 128, times y in double, then 2^(y log2 x)
// from a 128-entry table and a quadratic, rounded to Float. Every multiply-add is fused (FMADD, FNMSUB).
//@re D libsystem_m _powf
float LibmPowF(float x, float y) {
    if (x == 1.0f) {
        return x;
    }
    if (y == 1.0f) {
        return x * 1.0f;
    }
    std::uint32_t sign = 0;
    std::uint32_t ix = FloatBits(x);
    const std::uint32_t iy = FloatBits(y);
    const std::uint32_t yMagnitude = iy & 0x7fffffffu;
    if (yMagnitude - 1u >= 0x7f7fffffu) {
        // y is NaN, zero or infinite (0x2cdfecfec).
        if (static_cast<std::int32_t>(yMagnitude - 1u) > 0x7f7fffff) {
            return y * 1.0f;
        }
        if (yMagnitude - 1u > 0x7f7fffffu) {
            return FloatFromBits(sign | 0x3f800000u);
        }
        const std::uint32_t xMagnitude = ix & 0x7fffffffu;
        if (xMagnitude == 0) {
            return PowZeroOrInfinite(x, iy);
        }
        if (xMagnitude > 0x7f800000u) {
            return x * 1.0f;
        }
        if (xMagnitude == 0x3f800000u) {
            return FloatFromBits(sign | 0x3f800000u);
        }
        // Infinity when |x| > 1 and y > 0 or |x| < 1 and y < 0, else zero.
        const auto mask = static_cast<std::uint32_t>(static_cast<std::int32_t>((xMagnitude - 0x3f800000u) ^ iy) >> 31);
        return FloatFromBits(FloatBits(std::fabs(y)) & ~mask);
    }
    if (ix - 0x800000u >= 0x7f000000u) {
        // x is not positive and normal (0x2cdfed030).
        const std::uint32_t xMagnitude = ix & 0x7fffffffu;
        if (xMagnitude - 1u >= 0x7f7fffffu) {
            if (static_cast<std::int32_t>(xMagnitude - 1u) > 0x7f7fffff) {
                return x * 1.0f;
            }
            return PowZeroOrInfinite(x, iy);
        }
        if ((ix >> 31) != 0) {
            // x negative: y must be an integer, and an odd one keeps the sign.
            const int kind = yMagnitude < 0x3f800000u ? 0 : PowIntegerKind(yMagnitude);
            if (kind == 0) {
                const float infinity = FloatFromBits(0x7f800000u);
                return infinity - infinity;
            }
            if (kind == 2) {
                sign = 0x80000000u;
            }
            ix = xMagnitude;
            x = FloatFromBits(xMagnitude);
        }
        if (ix < 0x800000u) {
            // Subnormal: (bits | 1.0) - 1.0, its exponent bits less 126.
            const float scaled = FloatFromBits(FloatBits(x) | 0x3f800000u) - 1.0f;
            ix = FloatBits(scaled) - 0x3f000000u;
        }
    }
    const std::uint32_t tmp = ix - 0x3f338000u;
    const std::uint32_t index = (tmp >> 16) & 0x7fu;
    const std::uint32_t top = tmp & 0xff800000u;
    const std::uint32_t iz = ix - top;
    const std::int32_t k = static_cast<std::int32_t>(top) >> 16;
    const double invc = DoubleFromBits(PowLogTable[2 * index]);
    const double logc = DoubleFromBits(PowLogTable[2 * index + 1]);
    const double z = static_cast<double>(FloatFromBits(iz));
    const double r = std::fma(z, invc, -1.0);
    const double y0 = logc + static_cast<double>(k);
    const double r2 = r * r;
    double p = std::fma(r, DoubleFromBits(PowLogPolynomial[0]), DoubleFromBits(PowLogPolynomial[1]));
    const double q = std::fma(r, DoubleFromBits(PowLogPolynomial[2]), DoubleFromBits(PowLogPolynomial[3]));
    p = std::fma(p, r2, q);
    const double logx = std::fma(p, r, y0);
    double ylogx = static_cast<double>(y) * logx;
    ylogx = ylogx > 32768.0 ? 32768.0 : ylogx;   // FMIN with 0x40e0000000000000
    ylogx = ylogx < -32768.0 ? -32768.0 : ylogx; // FMAX with 0xc0e0000000000000
    const double kd = std::round(ylogx);          // FRINTA
    const auto ki = static_cast<std::int64_t>(kd); // FCVTAS
    const double rest = ylogx - kd;
    const std::uint64_t t = PowExpTable[static_cast<std::uint64_t>(ki) & 0x7fu] + (static_cast<std::uint64_t>(ki) << 45);
    const double s = DoubleFromBits(t);
    double e = std::fma(DoubleFromBits(PowExpPolynomial[0]), rest, DoubleFromBits(PowExpPolynomial[1]));
    e = e * rest;
    const double result = std::fma(e, s, s);
    return FloatFromBits(FloatBits(static_cast<float>(result)) ^ sign);
}

// Linear sRGB to the OKLab LMS rows, a sign-keeping cube root (powf of the magnitude by 0x3EAAAAAB, the sign put
// back), times the opacity; the four values (three LMS', opacity) times 128.
//@re D SwiftUICore _$s7SwiftUI5ColorV8ResolvedV14animatableDataAA14AnimatablePairVySfAHySfAHyS2fGGGvg
void ColorResolvedAnimatableData(const float* rgba, float* out4) {
    const float red = rgba[0];
    const float green = rgba[1];
    const float blue = rgba[2];
    const float opacity = rgba[3];
    if constexpr (LegacyInterpolation) {
        out4[0] = red * 128.0f;
        out4[1] = green * 128.0f;
        out4[2] = blue * 128.0f;
        out4[3] = opacity * 128.0f;
        return;
    }
    // l and m as a vector: (qword_19138E850 * red + qword_19138E858 * green) + qword_191384DB0 * blue.
    const float l = (0x1.a61d62p-2f * red + 0x1.129a2ep-1f * green) + 0x1.a57212p-5f * blue;
    const float m = (0x1.b1fa76p-3f * red + 0x1.5c84a6p-1f * green) + 0x1.b7e5e0p-4f * blue;
    // s from the immediates 0x3DB4D7EC, 0x3E903D74, 0x3F214649.
    const float s = (red * 0x1.69afd8p-4f + green * 0x1.207ae8p-2f) + blue * 0x1.428c92p-1f;
    const float third = 0x1.555556p-2f; // 0x3EAAAAAB
    const float rootL = std::copysign(LibmPowF(std::fabs(l), third), l);
    const float rootM = std::copysign(LibmPowF(std::fabs(m), third), m);
    const float rootS = std::copysign(LibmPowF(std::fabs(s), third), s);
    out4[0] = (rootL * opacity) * 128.0f;
    out4[1] = (rootM * opacity) * 128.0f;
    out4[2] = (opacity * rootS) * 128.0f;
    out4[3] = opacity * 128.0f;
}

// Every section of the Parameters but the update rate (+8): numbers copied, some doubles as Float, angles and colours
// as their animatable data, an optional section with its nil byte (zeros when nil). Bytes Apple's code never writes
// (+12..+15, the padding after each nil byte) are left as they are; the holes of its stack temporaries are zero here.
//@re D DesignLibrary DesignLibrary_GlassMaterialProvider_Parameters_animatableData_getter
void ParametersAnimatableData(const Parameters& value, ParametersAnimatable& result) {
    const std::uint8_t* parameters = value.Bytes;
    std::uint8_t* data = result.Bytes;
    const std::uint8_t* p = parameters;
    // Apple's stack slot var_F60, which builds the shadow, then the highlights, the Siri wave and the dimensionality
    // highlights in turn: what one leaves in the slot shows in the next one's unwritten words (Siri wave +12, +36).
    alignas(16) std::uint8_t slot[512] = {};

    Store<std::uint32_t>(data, 0, Load<std::uint32_t>(p, 0));                  // scale
    Store<std::uint64_t>(data, 4, Load<std::uint64_t>(p, ParametersPlatterOpacity)); // platter and content opacity

    // Shadow (+24, nil case from byte +144): seven doubles, the double +136, the YCC at +56, the float +128.
    const std::uint8_t* shadow = p + ParametersShadow;
    if (OptionalShadowCase(shadow) == 1) {
        ShadowDataNil(data + DataShadow);
    } else {
        std::memcpy(slot, shadow, 56);
        Store<std::uint64_t>(slot, 56, Load<std::uint64_t>(shadow, 136));
        YCCAnimatableData(shadow + 56, slot + 64);
        Store<std::uint32_t>(slot, 128, Load<std::uint32_t>(shadow, 128));
        ShadowDataPresent(slot);
        std::memcpy(data + DataShadow, slot, 133);
    }

    // Blur (+172, nil byte +40): its ten floats w0..w9 as [w1..w4], [w5..w8], w0, w9.
    const std::uint8_t* blur = p + ParametersBlur;
    if (blur[40] == 1) {
        std::memset(data + DataBlur, 0, 40);
        data[DataBlur + 40] = 1;
    } else {
        for (std::size_t index = 0; index < 8; ++index) {
            Store<std::uint32_t>(data, DataBlur + 4 * index, Load<std::uint32_t>(blur, 4 + 4 * index));
        }
        Store<std::uint32_t>(data, DataBlur + 32, Load<std::uint32_t>(blur, 0));
        Store<std::uint32_t>(data, DataBlur + 36, Load<std::uint32_t>(blur, 36));
        data[DataBlur + 40] = 0;
    }

    // Refraction (+216, nil byte +52): +0..+31, the doubles +32, +40 as Float, the word +48; zeros when nil.
    const std::uint8_t* refraction = p + ParametersRefraction;
    {
        std::uint8_t part[48];
        std::memcpy(part, refraction, 32);
        Store<float>(part, 32, static_cast<float>(Load<double>(refraction, 32)));
        Store<float>(part, 36, static_cast<float>(Load<double>(refraction, 40)));
        Store<std::uint32_t>(part, 40, Load<std::uint32_t>(refraction, 48));
        Store<std::uint32_t>(part, 44, 0);
        MaskedCopy(part, 48, refraction[52], data + DataRefraction);
    }

    // Face (+272, nil byte +84).
    const std::uint8_t* face = p + ParametersFace;
    if (face[84] == 1) {
        std::memset(data + DataFace, 0, 80);
        data[DataFace + 80] = 1;
    } else {
        FaceAnimatableData(face, data + DataFace);
        data[DataFace + 80] = 0;
    }

    // Edge bleed (+360, nil when byte +105 is 2): three doubles, the floats +24..+32 and bit 0 of byte +105 as 1.0 or
    // 0.0, then the YCC at +36.
    const std::uint8_t* edgeBleed = p + ParametersEdgeBleed;
    if (edgeBleed[105] == 2) {
        std::memset(data + DataEdgeBleed, 0, 112);
        data[DataEdgeBleed + 112] = 1;
    } else {
        std::uint8_t* out = data + DataEdgeBleed;
        Store<std::uint64_t>(out, 0, Load<std::uint64_t>(edgeBleed, 0));
        Store<std::uint64_t>(out, 8, Load<std::uint64_t>(edgeBleed, 8));
        Store<std::uint64_t>(out, 16, Load<std::uint64_t>(edgeBleed, 16));
        Store<std::uint64_t>(out, 24, 0);
        Store<std::uint32_t>(out, 32, Load<std::uint32_t>(edgeBleed, 24));
        Store<std::uint32_t>(out, 36, Load<std::uint32_t>(edgeBleed, 28));
        Store<std::uint32_t>(out, 40, Load<std::uint32_t>(edgeBleed, 32));
        Store<float>(out, 44, (edgeBleed[105] & 1) != 0 ? 1.0f : 0.0f);
        YCCAnimatableData(edgeBleed + 36, out + 48);
        out[112] = 0;
    }

    // Tinting (+468, nil byte +16).
    const std::uint8_t* tinting = p + ParametersTinting;
    MaskedCopy(tinting, 16, tinting[16], data + DataTinting);

    // Highlights (+488, nil case from byte +268): built in a temporary, set present in the slot, copied.
    std::uint8_t highlights[269];
    std::memcpy(highlights, p + ParametersHighlights, sizeof highlights);
    if (OptionalHighlightsCase(highlights) == 1) {
        HighlightsDataNil(data + DataHighlights);
    } else {
        std::uint8_t built[288] = {};
        HighlightsAnimatableData(highlights, built);
        std::memcpy(slot, built, sizeof built);
        HighlightsDataPresent(slot);
        std::memcpy(data + DataHighlights, slot, 289);
    }

    // Blur fill (+760, nil byte +16).
    const std::uint8_t* blurFill = p + ParametersBlurFill;
    MaskedCopy(blurFill, 16, blurFill[16], data + DataBlurFill);

    // Ring shadow (+784, nil byte +40): the doubles +0, +8, +16, +32 and the word +24.
    const std::uint8_t* ringShadow = p + ParametersRingShadow;
    {
        const bool nil = ringShadow[40] == 1;
        std::uint8_t* out = data + DataRingShadow;
        Store<std::uint64_t>(out, 0, nil ? 0 : Load<std::uint64_t>(ringShadow, 0));
        Store<std::uint64_t>(out, 8, nil ? 0 : Load<std::uint64_t>(ringShadow, 8));
        Store<std::uint64_t>(out, 16, nil ? 0 : Load<std::uint64_t>(ringShadow, 16));
        Store<std::uint64_t>(out, 24, nil ? 0 : Load<std::uint64_t>(ringShadow, 32));
        Store<std::uint32_t>(out, 32, nil ? 0 : Load<std::uint32_t>(ringShadow, 24));
        out[36] = nil ? 1 : 0;
    }

    // Dark specular (+832, nil byte +56): the doubles +0, +32, +40, +48, then the angles +8, +16, +24.
    const std::uint8_t* darkSpecular = p + ParametersDarkSpecular;
    if (darkSpecular[56] == 1) {
        std::memset(data + DataDarkSpecular, 0, 56);
        data[DataDarkSpecular + 56] = 1;
    } else {
        std::uint8_t* out = data + DataDarkSpecular;
        Store<std::uint64_t>(out, 0, Load<std::uint64_t>(darkSpecular, 0));
        Store<std::uint64_t>(out, 8, Load<std::uint64_t>(darkSpecular, 32));
        Store<std::uint64_t>(out, 16, Load<std::uint64_t>(darkSpecular, 40));
        Store<std::uint64_t>(out, 24, Load<std::uint64_t>(darkSpecular, 48));
        Store<double>(out, 32, AngleAnimatableData(Load<double>(darkSpecular, 8)));
        Store<double>(out, 40, AngleAnimatableData(Load<double>(darkSpecular, 16)));
        Store<double>(out, 48, AngleAnimatableData(Load<double>(darkSpecular, 24)));
        out[56] = 0;
    }

    // SDR adjustment (+992, nil byte +32): the word pair +0, then the doubles +16, +24 as Float and the word +8.
    const std::uint8_t* sdr = p + ParametersSDRAdjustment;
    if (sdr[32] == 1) {
        std::memset(data + DataSDRAdjustment, 0, 32);
        data[DataSDRAdjustment + 32] = 1;
    } else {
        std::uint8_t* out = data + DataSDRAdjustment;
        Store<std::uint64_t>(out, 0, Load<std::uint64_t>(sdr, 0));
        Store<std::uint64_t>(out, 8, 0);
        Store<float>(out, 16, static_cast<float>(Load<double>(sdr, 16)));
        Store<float>(out, 20, static_cast<float>(Load<double>(sdr, 24)));
        Store<std::uint32_t>(out, 24, Load<std::uint32_t>(sdr, 8));
        Store<std::uint32_t>(out, 28, 0);
        out[32] = 0;
    }

    LensingData(p + ParametersContentLensing, data + DataContentLensing);
    LensingData(p + ParametersBackdropLensing, data + DataBackdropLensing);

    // Control content lensing (+1144) and control displacement (+1176), nil byte +24: three words of 8 bytes, then 0.
    constexpr std::size_t words[2][2] = {{ParametersControlContentLensing, DataControlContentLensing},
                                         {ParametersControlDisplacement, DataControlDisplacement}};
    for (const auto& [from, to] : words) {
        const bool nil = p[from + 24] == 1;
        for (std::size_t offset = 0; offset < 24; offset += 8) {
            Store<std::uint64_t>(data, to + offset, nil ? 0 : Load<std::uint64_t>(p, from + offset));
        }
        Store<std::uint64_t>(data, to + 24, 0);
        data[to + 32] = nil ? 1 : 0;
    }

    // Contrast edge (+1208) and inner glow (+1232), nil byte +16: two floats and the double +8 as Float.
    constexpr std::size_t pairs[2][2] = {{ParametersContrastEdge, DataContrastEdge}, {ParametersInnerGlow, DataInnerGlow}};
    for (const auto& [from, to] : pairs) {
        if (p[from + 16] == 1) {
            std::memset(data + to, 0, 16);
            data[to + 16] = 1;
            continue;
        }
        Store<std::uint64_t>(data, to, Load<std::uint64_t>(p, from));
        Store<float>(data, to + 8, static_cast<float>(Load<double>(p, from + 8)));
        Store<std::uint32_t>(data, to + 12, 0);
        data[to + 16] = 0;
    }

    // Radiosity (+1256, nil byte +32).
    const std::uint8_t* radiosity = p + ParametersRadiosity;
    MaskedCopy(radiosity, 32, radiosity[32], data + DataRadiosity);

    // Intelligence (+896, nil byte +32): the word +0, the doubles +8, +16, +24 as Float, the word +4.
    const std::uint8_t* intelligence = p + ParametersIntelligence;
    if (intelligence[32] == 1) {
        std::memset(data + DataIntelligence, 0, 20);
        data[DataIntelligence + 20] = 1;
    } else {
        std::uint8_t* out = data + DataIntelligence;
        Store<std::uint32_t>(out, 0, Load<std::uint32_t>(intelligence, 0));
        Store<float>(out, 4, static_cast<float>(Load<double>(intelligence, 8)));
        Store<float>(out, 8, static_cast<float>(Load<double>(intelligence, 16)));
        Store<float>(out, 12, static_cast<float>(Load<double>(intelligence, 24)));
        Store<std::uint32_t>(out, 16, Load<std::uint32_t>(intelligence, 4));
        out[20] = 0;
    }

    LensingData(p + ParametersBackgroundAberrationLensing, data + DataBackgroundAberrationLensing);

    // Siri wave (+1296, case from +328): its head built in the slot (the slot's words +12 and +36 are not written),
    // the rest from +48 through sub_195E8AF24.
    const std::uint8_t* siriWave = p + ParametersSiriWave;
    if (SiriWaveCase(siriWave) == 1) {
        SiriWaveDataNil(data + DataSiriWave);
    } else {
        Store<std::uint32_t>(slot, 0, Load<std::uint32_t>(siriWave, 0));
        Store<float>(slot, 4, static_cast<float>(Load<double>(siriWave, 8)));
        Store<float>(slot, 8, static_cast<float>(Load<double>(siriWave, 16)));
        Store<std::uint64_t>(slot, 16, Load<std::uint64_t>(siriWave, 24));
        Store<std::uint32_t>(slot, 24, Load<std::uint32_t>(siriWave, 32));
        Store<std::uint32_t>(slot, 28, 0);
        Store<std::uint32_t>(slot, 32, Load<std::uint32_t>(siriWave, 36));
        Store<std::uint64_t>(slot, 40, Load<std::uint64_t>(siriWave, 40));
        SiriWaveTailAnimatableData(siriWave + 48, slot + 48);
        SiriWaveDataPresent(slot);
        std::memcpy(data + DataSiriWave, slot, 193);
    }

    // Dimensionality highlights (+1648, case from byte +480): built in a temporary, copied through the slot.
    const std::uint8_t* dimensionality = p + ParametersDimensionalityHighlights;
    if (DimensionalityCase(dimensionality) == 1) {
        DimensionalityDataNil(slot);
    } else {
        std::uint8_t built[501] = {};
        DimensionalityAnimatableData(dimensionality, built);
        DimensionalityDataPresent(built);
        std::memcpy(slot, built, sizeof built);
    }
    std::memcpy(data + DataDimensionality, slot, 501);

    // Contour gradient (+2136, nil byte +52): the word +0, two zero words, the colours +4 and +20, the eight bytes
    // +40 as they are, the word +48.
    const std::uint8_t* contour = p + ParametersContourGradient;
    std::uint8_t* out = data + DataContourGradient;
    if (contour[52] == 1) {
        std::memset(out, 0, 60);
        out[60] = 1;
    } else {
        Store<std::uint32_t>(out, 0, Load<std::uint32_t>(contour, 0));
        Store<std::uint32_t>(out, 4, 0);
        Store<std::uint64_t>(out, 8, 0);
        ColorData(contour + 4, out + 16);
        ColorData(contour + 20, out + 32);
        Store<std::uint64_t>(out, 48, Load<std::uint64_t>(contour, 40));
        Store<std::uint32_t>(out, 56, Load<std::uint32_t>(contour, 48));
        out[60] = 0;
    }
}

// Zeros with every nil byte set: 148, 200, 256, 352, 480, 512, 816, 848, 900, 968, 1008, 1088, 1168, 1216, 1264,
// 1296, 1328, 1376, 1412, 1488, 1696, 2212, 2284 (the four parts built by their nil functions). The padding Apple's
// code copies from its stack (+12..+15, +513..+527, +1489..+1503, +1697..+1711) is zero here.
//@re D DesignLibrary DesignLibrary_GlassMaterialProvider_Parameters_AnimatableData_zero_getter
void AnimatableDataZero(ParametersAnimatable& result) {
    std::uint8_t* data = result.Bytes;
    std::memset(data, 0, DataSize);
    ShadowDataNil(data + DataShadow);
    HighlightsDataNil(data + DataHighlights);
    SiriWaveDataNil(data + DataSiriWave);
    DimensionalityDataNil(data + DataDimensionality);
    constexpr std::size_t nils[] = {DataBlur + 40, DataRefraction + 48, DataFace + 80, DataEdgeBleed + 112, DataTinting + 16,
                                  DataBlurFill + 16, DataRingShadow + 36, DataDarkSpecular + 56, DataSDRAdjustment + 32,
                                  DataContentLensing + 64, DataBackdropLensing + 64, DataControlContentLensing + 32,
                                  DataControlDisplacement + 32, DataContrastEdge + 16, DataInnerGlow + 16,
                                  DataRadiosity + 32, DataIntelligence + 20, DataBackgroundAberrationLensing + 64,
                                  DataContourGradient + 60};
    for (const std::size_t nil : nils) {
        data[nil] = 1;
    }
}

} // namespace Glassier::Material::Recipe
