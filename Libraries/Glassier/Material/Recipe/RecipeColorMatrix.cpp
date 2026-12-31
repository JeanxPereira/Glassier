// The color matrices of DesignLibrary's layers (26B131): the YCC adjustment and the tint, dodge and
// burn of a fill, quantized, as the color matrix of a Parameters.YCC builds them (sub_195ED180C),
// on SwiftUICore's _ColorMatrix product and Color.Resolved's encoded components; each
// is the same on 26A434.
// Judged: Glassier-Evidence\Tools\Glass\YCCColorMatrixCases.py.
#include "RecipeInternal.h"

#include <Glassier/Material/GlassRecipe.h>

#include <bit>
#include <cmath>

#pragma clang fp contract(off)

namespace Glassier::Material::Recipe {
namespace {

using Matrix = RecipeColorMatrix;

//@own: a matrix of the bits of its twenty floats
Matrix OfWords(const std::uint32_t (&words)[20]) {
    Matrix m;
    for (int i = 0; i < 20; ++i) m.M[i] = std::bit_cast<float>(words[i]);
    return m;
}

// RGB to YCbCr (BT.709 luma, the chroma differences offset by one half): xmmword_195FB4220..40 and
// the stores after them.
//@re D DesignLibrary sub_195F812C0
const Matrix& RGBToYCC() {
    static const Matrix m = OfWords({0x3E59B3D0, 0x3F371759, 0x3D93DD98, 0, 0, 0xBDEAB368, 0xBEC55326, 0x3F000000, 0,
                                     0x3F000000, 0x3F000000, 0xBEE88CE7, 0xBD3B98C8, 0, 0x3F000000, 0, 0, 0, 0x3F800000,
                                     0});
    return m;
}

// YCbCr to RGB: xmmword_195FB4250..70 and the stores after them.
//@re D DesignLibrary sub_195F81314
const Matrix& YCCToRGB() {
    static const Matrix m = OfWords({0x3F800000, 0, 0x3FC9930C, 0, 0xBF49930C, 0x3F800000, 0xBE3FCB92, 0xBEEFAACE, 0,
                                     0x3EA7C84B, 0x3F800000, 0x3FED844D, 0, 0, 0xBF6D844D, 0, 0, 0, 0x3F800000, 0});
    return m;
}

} // namespace

// lhs applied after rhs, each element's terms in the order the binary sums them.
//@re D SwiftUICore _$s7SwiftUI12_ColorMatrixV1moiyA2C_ACtFZ
Matrix Multiply(const Matrix& lhs, const Matrix& rhs) {
    const float* l = lhs.M;
    const float* r = rhs.M;
    Matrix o;
    o.M[0] = (((r[15] * l[3]) + (r[10] * l[2])) + (r[5] * l[1])) + (r[0] * l[0]);
    o.M[1] = (((r[16] * l[3]) + (r[11] * l[2])) + (r[6] * l[1])) + (r[1] * l[0]);
    o.M[2] = (((r[17] * l[3]) + (r[12] * l[2])) + (r[7] * l[1])) + (r[2] * l[0]);
    o.M[3] = (((r[18] * l[3]) + (r[13] * l[2])) + (r[8] * l[1])) + (r[3] * l[0]);
    o.M[4] = l[4] + ((((l[3] * r[19]) + (l[2] * r[14])) + (r[9] * l[1])) + (r[4] * l[0]));
    o.M[5] = (r[0] * l[5]) + (((r[15] * l[8]) + (r[10] * l[7])) + (r[5] * l[6]));
    o.M[6] = (r[1] * l[5]) + (((r[16] * l[8]) + (r[11] * l[7])) + (r[6] * l[6]));
    o.M[7] = (l[5] * r[2]) + (((r[17] * l[8]) + (r[12] * l[7])) + (r[7] * l[6]));
    o.M[8] = (((l[8] * r[18]) + (l[7] * r[13])) + (l[6] * r[8])) + (l[5] * r[3]);
    o.M[9] = ((((l[8] * r[19]) + (l[7] * r[14])) + (l[6] * r[9])) + (r[4] * l[5])) + l[9];
    o.M[10] = (((r[15] * l[13]) + (r[10] * l[12])) + (r[5] * l[11])) + (l[10] * r[0]);
    o.M[11] = (((r[16] * l[13]) + (r[11] * l[12])) + (r[6] * l[11])) + (l[10] * r[1]);
    o.M[12] = (((r[17] * l[13]) + (r[12] * l[12])) + (r[7] * l[11])) + (l[10] * r[2]);
    o.M[13] = (((l[13] * r[18]) + (r[13] * l[12])) + (l[11] * r[8])) + (l[10] * r[3]);
    o.M[14] = ((((l[13] * r[19]) + (r[14] * l[12])) + (l[11] * r[9])) + (r[4] * l[10])) + l[14];
    o.M[15] = (((r[15] * l[18]) + (r[10] * l[17])) + (r[5] * l[16])) + (r[0] * l[15]);
    o.M[16] = (((r[16] * l[18]) + (r[11] * l[17])) + (r[6] * l[16])) + (r[1] * l[15]);
    o.M[17] = (((r[17] * l[18]) + (r[12] * l[17])) + (r[7] * l[16])) + (l[15] * r[2]);
    o.M[18] = (((r[18] * l[18]) + (r[13] * l[17])) + (r[8] * l[16])) + (l[15] * r[3]);
    o.M[19] = ((((l[18] * r[19]) + (l[17] * r[14])) + (r[9] * l[16])) + (l[15] * r[4])) + l[19];
    return o;
}

// The encoded (sRGB transfer) value of a linear component, the sign kept.
//@re D SwiftUICore _$s7SwiftUI5ColorV8ResolvedV3redSfvg
float Encoded(float value) {
    const float magnitude = value > 0.0f ? value : -value;
    float result;
    if (magnitude <= std::bit_cast<float>(0x3B4D2E1Cu)) {
        result = magnitude * std::bit_cast<float>(0x414EB852u);
    } else if (magnitude == 1.0f) {
        result = 1.0f;
    } else {
        result = PowF(magnitude, std::bit_cast<float>(0x3ED55555u)) * std::bit_cast<float>(0x3F870A3Du) +
                 std::bit_cast<float>(0xBD6147AEu);
    }
    return value > 0.0f ? result : -result;
}

namespace {

// The luma stretched between black and white: with `normalized` the scale is white - black and the
// offset black; else the reciprocal (2^-23 for a zero range) and its negated product with black.
//@re D DesignLibrary sub_195F81364
Matrix Levels(bool normalized, const Matrix& self, float black, float white) {
    if (white == 1.0f && black == 0.0f) return self;
    float scale = white - black;
    if (!normalized) {
        const float reciprocal = 1.0f / scale;
        scale = scale == 0.0f ? std::bit_cast<float>(0x34000000u) : reciprocal;
        black = -(scale * black);
    }
    Matrix levels;
    levels.M[0] = scale;
    levels.M[4] = black;
    levels.M[6] = 1.0f;
    levels.M[12] = 1.0f;
    levels.M[18] = 1.0f;
    return Multiply(levels, self);
}

// The chroma rotated by `angle`; the matrix itself for a zero angle.
//@re D DesignLibrary sub_195F8144C
Matrix HueRotation(const Matrix& self, double angle) {
    if (AngleEqual(angle, 0.0)) return self;
    const float sine = static_cast<float>(std::sin(angle));
    const float cosine = static_cast<float>(std::cos(angle) + -1.0);
    const float diagonal = cosine + 1.0f;
    const float half = cosine * 0.5f;
    Matrix rotation;
    rotation.M[0] = 1.0f;
    rotation.M[6] = diagonal;
    rotation.M[7] = -sine;
    rotation.M[9] = (sine * 0.5f) - half;
    rotation.M[11] = sine;
    rotation.M[12] = diagonal;
    rotation.M[14] = (sine * -0.5f) - half;
    rotation.M[18] = 1.0f;
    return Multiply(rotation, self);
}

//@own: the chroma scaling about its centre that Adjust builds in line
Matrix Saturating(float saturation) {
    Matrix m;
    m.M[0] = 1.0f;
    m.M[6] = saturation;
    m.M[9] = 0.5f - (saturation * 0.5f);
    m.M[12] = saturation;
    m.M[14] = m.M[9];
    m.M[18] = 1.0f;
    return m;
}

} // namespace

// The adjustment in YCC of black, white, saturation and hue; `self` when nothing is adjusted. With
// `normalized` the levels come before the saturation, else after.
//@re D DesignLibrary sub_195F7FE60
Matrix Adjust(const Matrix& self, bool normalized, float black, float white, float saturation, double hue) {
    if (white == 1.0f && black == 0.0f && saturation == 1.0f && AngleEqual(hue, 0.0)) return self;
    const Matrix luma = Multiply(RGBToYCC(), self);
    Matrix chosen;
    if (normalized) {
        const Matrix levelled = Levels(true, luma, black, white);
        chosen = saturation == 1.0f ? levelled : Multiply(Saturating(saturation), levelled);
    } else {
        const Matrix saturated = saturation == 1.0f ? luma : Multiply(Saturating(saturation), luma);
        chosen = Levels(false, saturated, black, white);
    }
    return Multiply(YCCToRGB(), HueRotation(chosen, hue));
}

// `self` mixed toward a color by its opacity.
//@re D DesignLibrary sub_195F80198
Matrix Tint(const Matrix& self, const float* color) {
    const float red = Encoded(color[0]);
    const float green = Encoded(color[1]);
    const float blue = Encoded(color[2]);
    const float a = color[3];
    const float rest = 1.0f - a;
    const float* m = self.M;
    Matrix o;
    for (int i = 0; i < 20; ++i) o.M[i] = m[i] * rest;
    o.M[4] = (rest * m[4]) + (a * red);
    o.M[9] = (rest * m[9]) + (a * green);
    o.M[14] = (a * blue) + (rest * m[14]);
    o.M[18] = a + (m[18] * rest);
    return o;
}

// `self` through the color dodge of a color: each channel times the opacity, held at 0.99609375 at
// most, c / (1 - c) + 1 on the diagonal.
//@re D DesignLibrary sub_195F80488
Matrix Dodge(const Matrix& self, const float* color) {
    const float limit = std::bit_cast<float>(0x3F7F0000u);
    const float opacity = color[3];
    float channel[3];
    for (int c = 0; c < 3; ++c) {
        const float scaled = opacity * Encoded(color[c]);
        channel[c] = scaled <= limit ? scaled : limit;
    }
    Matrix dodge;
    dodge.M[0] = (channel[0] / (1.0f - channel[0])) + 1.0f;
    dodge.M[6] = (channel[1] / (1.0f - channel[1])) + 1.0f;
    dodge.M[12] = (channel[2] / (1.0f - channel[2])) + 1.0f;
    dodge.M[18] = 1.0f;
    return Multiply(dodge, self);
}

// `self` through the color burn of a color: each channel weighted toward one by the opacity, its
// reciprocal (9999 below 2^-8) on the diagonal and one less it in the bias.
//@re D DesignLibrary sub_195F80310
Matrix Burn(const Matrix& self, const float* color) {
    const float rest = 1.0f - color[3];
    const float weight = 1.0f - rest;
    const float floor = std::bit_cast<float>(0x3B800000u);
    float reciprocal[3];
    for (int c = 0; c < 3; ++c) {
        const float v = rest + (weight * Encoded(color[c]));
        reciprocal[c] = v >= floor ? 1.0f / v : 9999.0f;
    }
    Matrix burn;
    burn.M[0] = reciprocal[0];
    burn.M[4] = 1.0f - reciprocal[0];
    burn.M[6] = reciprocal[1];
    burn.M[9] = 1.0f - reciprocal[1];
    burn.M[12] = reciprocal[2];
    burn.M[14] = 1.0f - reciprocal[2];
    burn.M[18] = 1.0f;
    return Multiply(burn, self);
}

namespace {

// Each element within `threshold` of zero dropped, then rounded to a multiple of `step` (ties away
// from zero).
//@re D DesignLibrary sub_195F805D0
Matrix Quantize(const Matrix& self, float threshold, float step) {
    Matrix o;
    for (int i = 0; i < 20; ++i) {
        float x = self.M[i];
        if (threshold > x && x > -threshold) x = 0.0f;
        o.M[i] = std::round(x / step) * step;
    }
    return o;
}

} // namespace

// The identity adjusted (normalized) by the YCC's black, white and saturation, then tinted, dodged
// and burned by the fills it has, then quantized (1e-12, 1e-4).
//@re D DesignLibrary sub_195ED180C
RecipeColorMatrix YCCColorMatrix(const std::uint8_t* ycc) {
    Matrix identity;
    identity.M[0] = identity.M[6] = identity.M[12] = identity.M[18] = 1.0f;
    Matrix m = Adjust(identity, true, Load<float>(ycc, 0), Load<float>(ycc, 4), Load<float>(ycc, 8), 0.0);
    float color[4];
    if (ycc[28] != 1) {
        std::memcpy(color, ycc + 12, 16);
        m = Tint(m, color);
    }
    if (ycc[48] != 1) {
        std::memcpy(color, ycc + 32, 16);
        m = Dodge(m, color);
    }
    if (ycc[68] != 1) {
        std::memcpy(color, ycc + 52, 16);
        m = Burn(m, color);
    }
    return Quantize(m, std::bit_cast<float>(730643660u), std::bit_cast<float>(953267991u));
}

} // namespace Glassier::Material::Recipe
