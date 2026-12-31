// The color matrix of a tinted glass (DesignLibrary sub_195EBADE8, 26B131) and the color math under it: the HSL
// conversions, the color mix, the blend of two colors into a matrix, the matrix along a color, and the matrix scale and
// add. Read on 26B131's disassembly (26A434's is sub_23F507750). Each float operation rounds once, in the binary's order.
// Judged: Glassier-Evidence\Tools\Glass\TintCases.py.
#include "RegularRecipeInternal.h"

#include "Material/Recipe/Defaults.h"
#include <Glassier/Material/RegularRecipe.h>
#include <Glassier/Material/TintColorMatrix.h>

#include <bit>
#include <cstdint>

#pragma clang fp contract(off)

namespace Glassier::Material::Recipe {
namespace {

using Matrix = RecipeColorMatrix;

//@own: a float of its bits
constexpr float Bits(std::uint32_t bits) {
    return std::bit_cast<float>(bits);
}

struct HSL {
    double Hue; // radians
    float Saturation;
    float Lightness;
    float Opacity;
};

// One channel of the HSL to RGB conversion: t wrapped into [0, 1], then the piecewise ramp between p and q.
//@re D DesignLibrary sub_195F7FB8C
float HueChannel(float p, float q, float t) {
    const float shifted = t + 1.0f;
    t = t < 0.0f ? shifted : t;
    const float lowered = t + -1.0f;
    t = t > 1.0f ? lowered : t;
    if (t < Bits(0x3E2AAAABu)) {
        float v = q - p;
        v = v * 6.0f;
        v = v * t;
        return p + v;
    }
    if (t < 0.5f) return q;
    if (t < Bits(0x3F2AAAABu)) {
        float v = q - p;
        const float remaining = Bits(0x3F2AAAABu) - t;
        v = v * remaining;
        v = v * 6.0f;
        return p + v;
    }
    return p;
}

//@own: a channel held in [0, 1] as the conversion's two selects do it (NaN to zero)
float Unit(float v) {
    v = v >= 0.0f ? v : 0.0f;
    return v > 1.0f ? 1.0f : v;
}

// The sRGB color of a hue (radians), saturation and lightness, the opacity kept.
//@re D DesignLibrary sub_195F7F998
ResolvedColor HSLToColor(double hue, float saturation, float lightness, float opacity) {
    float red = lightness;
    float green = lightness;
    float blue = lightness;
    if (!(saturation == 0.0f)) {
        const double degrees = hue * std::bit_cast<double>(0x404CA5DC1A63C1F8ull);
        const float turns = static_cast<float>(degrees / std::bit_cast<double>(0x4076800000000000ull));
        const float sum = saturation + lightness;
        const float product = saturation * lightness;
        const float low = sum - product;
        const float lifted = saturation + 1.0f;
        const float high = lightness * lifted;
        const float q = lightness < 0.5f ? high : low;
        const float p = (lightness + lightness) - q;
        red = Unit(HueChannel(p, q, turns + Bits(0x3EAAAAABu)));
        green = Unit(HueChannel(p, q, turns));
        blue = Unit(HueChannel(p, q, turns + Bits(0xBEAAAAABu)));
    }
    return ResolvedSRGB(red, green, blue, opacity);
}

// The hue (radians), saturation and lightness of a color's encoded components, the opacity kept.
//@re D DesignLibrary sub_195F7FC20
HSL ColorToHSL(ResolvedColor color) {
    const float r = Encoded(color.Red);
    const float g = Encoded(color.Green);
    const float b = Encoded(color.Blue);
    const float lower = g < r ? g : r;
    const float lowest = b < lower ? b : lower;
    const float upper = r <= g ? g : r;
    const float highest = upper <= b ? b : upper;
    const float sum = highest + lowest;
    const float lightness = sum * 0.5f;
    const float spread = highest - lowest;
    const float distance = spread < 0.0f ? -spread : spread;
    float saturation = 0.0f;
    float h = 0.0f;
    if (!(distance < Bits(0x39B504F3u))) {
        const float span = highest - lowest;
        float denominator = 2.0f - highest;
        denominator = denominator - lowest;
        denominator = lightness > 0.5f ? denominator : sum;
        saturation = span / denominator;
        if (highest == r) {
            const float wrap = g < b ? 6.0f : 0.0f;
            const float part = (g - b) / span;
            h = wrap + part;
        } else if (highest == g) {
            const float part = (b - r) / span;
            h = part + 2.0f;
        } else {
            const float part = (r - g) / span;
            h = part + 4.0f;
        }
    }
    const float degrees = h * Bits(0x42700000u);
    return {static_cast<double>(degrees) * std::bit_cast<double>(0x3F91DF46A2529D39ull), saturation, lightness,
            color.Opacity};
}

// `self` through the matrix that sends black to `b` and white to `a` (each over white by its opacity), channel by
// channel.
//@re D DesignLibrary sub_195F81550
Matrix BlendColors(const Matrix& self, ResolvedColor a, ResolvedColor b) {
    const float redA = Encoded(a.Red);
    const float redB = Encoded(b.Red);
    const float rest = 1.0f - b.Opacity;
    const float strength = 1.0f - rest;
    const float zero = rest * 0.0f;
    const float offsetRed = zero + (strength * redB);
    const float aRest = 1.0f - a.Opacity;
    const float aStrength = 1.0f - aRest;
    const float scaleRed = (aRest + (aStrength * redA)) - offsetRed;
    const float greenA = Encoded(a.Green);
    const float offsetGreen = zero + (strength * Encoded(b.Green));
    const float scaleGreen = (aRest + (aStrength * greenA)) - offsetGreen;
    const float blueA = Encoded(a.Blue);
    const float offsetBlue = zero + (strength * Encoded(b.Blue));
    const float scaleBlue = (aRest + (aStrength * blueA)) - offsetBlue;
    Matrix next;
    next.M[0] = scaleRed;
    next.M[4] = offsetRed;
    next.M[6] = scaleGreen;
    next.M[9] = offsetGreen;
    next.M[12] = scaleBlue;
    next.M[14] = offsetBlue;
    next.M[18] = 1.0f; // xmmword_195FA3780 at +0x3C
    return Multiply(next, self);
}

// self + other, element by element.
//@re D DesignLibrary sub_195F81730
void Add(Matrix& self, const Matrix& other) {
    for (int i = 0; i < 20; ++i) self.M[i] = other.M[i] + self.M[i];
}

// self times a factor, rounded to a float first.
//@re D DesignLibrary sub_195F8176C
void Scale(Matrix& self, double factor) {
    const float scale = static_cast<float>(factor);
    for (int i = 0; i < 20; ++i) self.M[i] = self.M[i] * scale;
}

// The matrix that moves a color along the direction of `color` (toward it when `lighten`, else away from white along
// its complement), by `amount` over the squared length, `t` the share kept; a degenerate direction gives the inverse
// (1 - x). The vector code's lanes, one by one.
//@re D DesignLibrary sub_195F819F8
Matrix Along(bool lighten, ResolvedColor color, float amount, float t) {
    const float r = Encoded(color.Red);
    const float g = Encoded(color.Green);
    const float b = Encoded(color.Blue);
    const float epsilon = Bits(0x358637BDu);
    // v3 and v2 as the vector code leaves them, s4 the first element, the three biases.
    float v3[4] = {0.0f, -1.0f, 0.0f, 0.0f}; // xmmword_195FB4280
    float v2[4] = {-1.0f, 0.0f, 0.0f, 0.0f}; // xmmword_195FB4290
    float s4 = -1.0f;
    float biasRed = 1.0f;
    float biasGreen = 1.0f;
    float biasBlue = 1.0f;
    if (lighten) {
        float n = r * r;
        n = n + (g * g);
        n = n + (b * b);
        if (n > epsilon) {
            const float k = amount / n;
            const float x[3] = {b, g, r};
            const float oneMinusT = 1.0f - t;
            const float complement[3] = {1.0f - b, 1.0f - t, 1.0f - r};
            const float first[3] = {oneMinusT, 1.0f - g, oneMinusT};
            float a[3];
            for (int i = 0; i < 3; ++i) {
                const float kept = x[i] * t;
                const float moved = first[i] * complement[i];
                a[i] = (kept + moved) * k;
            }
            s4 = r * a[2];
            const float z[4] = {a[0], a[0], a[0], a[1]};
            const float tb[4] = {a[2], a[1], a[1], a[2]};
            const float lanes2[4] = {b, g, r, b};
            const float lanes3[4] = {b, g, r, g};
            for (int i = 0; i < 4; ++i) {
                v2[i] = lanes2[i] * z[i];
                v3[i] = lanes3[i] * tb[i];
            }
            biasRed = r;
            biasGreen = g;
            biasBlue = b;
        }
    } else {
        const float x[3] = {b, g, r};
        const float c[3] = {1.0f - b, 1.0f - g, 1.0f - r};
        const float oneMinusG = 1.0f - g;
        float n = oneMinusG * oneMinusG;
        const float squares[3] = {c[0] * c[0], c[1] * c[1], c[2] * c[2]};
        n = squares[2] + n;
        n = n + squares[0];
        if (n > epsilon) {
            const float k = amount / n;
            const float pair = c[2] + oneMinusG;
            const float total = pair + c[0];
            const float oneMinusT = 1.0f - t;
            float a[3];
            for (int i = 0; i < 3; ++i) {
                const float scaled = x[i] * oneMinusT;
                a[i] = (t + scaled) * k;
            }
            s4 = c[2] * a[2];
            const float z[4] = {a[0], a[0], a[0], a[1]};
            const float tb[4] = {a[2], a[1], a[1], a[2]};
            const float lanes2[4] = {c[0], c[1], c[2], c[0]};
            const float lanes3[4] = {c[0], c[1], c[2], c[1]};
            for (int i = 0; i < 4; ++i) {
                v2[i] = lanes2[i] * z[i];
                v3[i] = lanes3[i] * tb[i];
            }
            biasRed = r - (total * a[2]);
            biasGreen = g - (total * a[1]);
            biasBlue = b - (total * a[0]);
        }
    }
    Matrix out;
    out.M[0] = s4;
    out.M[1] = v3[3];
    out.M[2] = v3[0];
    out.M[4] = biasRed;
    out.M[5] = v3[2];
    out.M[6] = v3[1];
    out.M[7] = v2[3];
    out.M[9] = biasGreen;
    out.M[10] = v2[2];
    out.M[11] = v2[1];
    out.M[12] = v2[0];
    out.M[14] = biasBlue;
    out.M[18] = color.Opacity;
    return out;
}

//@own: the identity the function writes by pieces (the stores of 1.0 and qword_195F90C38)
Matrix Identity() {
    Matrix m;
    m.M[0] = m.M[6] = m.M[12] = m.M[18] = 1.0f;
    return m;
}

//@own: the identity with an offset in the color rows' bias, as the function writes it (xmmword_195FA3750..80 and three stores)
Matrix IdentityWithOffset(float offset) {
    Matrix m = Identity();
    m.M[4] = offset;
    m.M[9] = offset;
    m.M[14] = offset;
    return m;
}

//@own: the half-gain matrix with the given biases (xmmword_195FA3790..B0), the opacity in the alpha row
Matrix HalfGain(float red, float green, float blue, float opacity) {
    Matrix m;
    m.M[0] = 0.5f;
    m.M[4] = red;
    m.M[6] = 0.5f;
    m.M[9] = green;
    m.M[12] = 0.5f;
    m.M[14] = blue;
    m.M[18] = opacity;
    return m;
}

//@own: the comparison n < (sign-extended half : value) the function makes on 128 bits (CMP and NGCS)
bool SignedLess(std::uint64_t n, std::uint16_t half, std::uint64_t value) {
    const std::int64_t high = static_cast<std::int16_t>(half);
    return high > 0 || (high == 0 && n < value);
}

//@own: the Defaults singleton's settings byte 12, which the function reads at +0x9C when the observer is null (+0x34 under the lock otherwise)
bool DefaultsTintFlag() {
    return SharedDefaultsSettings().Byte12 == 1;
}

// The blend's inputs, as the paths into it (0x195ebb414 and after) leave them.
struct BlendInputs {
    ResolvedColor White;      // s0..s3: [0x30], [0x40], [0x28], s13
    ResolvedColor Black;      // s4..s7: s15, s12, s11, s14
    bool Normalized;          // w0
    float AdjustBlack;        // s10
    float AdjustWhite;        // s9
    float AdjustSaturation;   // s2
    float Opacity;            // s8
    bool Direct;              // w22: the blend is the result
};

} // namespace

//@own: the hue conversion and back, as SliderSpecModifier calls them
ResolvedColor MutedColor(const ResolvedColor& color, float saturation, float lightness) {
    const HSL hsl = ColorToHSL(color);
    return HSLToColor(hsl.Hue, hsl.Saturation * saturation, lightness, 1.0f);
}

// The tint's color matrix. The color's HSL (on its encoded components) picks the path: a YCC adjustment of the identity
// (the recipe (0, 0, 1) without style bit 0, and the gray tints), a tint, burn and dodge of the identity (a gray tint
// with the feature on), the blend of two colors derived from the tint (the recipe's values 0, 1, 2 and 4), a half gain
// mixed with the matrix along the tint (values 3 and above), or, with the flag 0, a blend mixed with an offset identity
// by the value's float.
//@re D DesignLibrary sub_195EBADE8
RecipeColorMatrix GlassTintColorMatrix(bool dark, std::uint32_t styleFlags, const TintRecipe& recipe,
                                       const std::uint8_t* features, ResolvedColor color, float platter) {
    const std::uint64_t value = recipe.Value;
    const std::uint16_t half = recipe.Half;
    const std::uint8_t flag = recipe.Flag;
    const HSL hsl = ColorToHSL(color);
    const float lightness = hsl.Lightness;
    const float saturation = hsl.Saturation;
    // w22: light, or the recipe (1, 0, 1).
    const bool light = !dark || (value == 1 && half == 0 && flag == 1);
    const float opacity = color.Opacity * platter; // s8
    // w21: the features object's state, 2 (or no object) asking the Defaults.
    const bool feature =
        (features == nullptr || features[16] == 2) ? DefaultsTintFlag() : features[16] != 0;
    const bool styleBit0 = (styleFlags & 1) != 0;
    const bool zeroValue = (value | half) == 0;

    const auto withOpacity = [&](Matrix m) {
        m.M[18] = opacity * m.M[18];
        return m;
    };

    // The blend of two colors and what follows it (0x195ebb444..0x195ebb890).
    const auto blend = [&](const BlendInputs& in) -> Matrix {
        const Matrix identity = Identity();
        const bool adjusted = !(in.AdjustWhite == 1.0f && in.AdjustSaturation == 1.0f && in.AdjustBlack == 0.0f);
        const Matrix self = adjusted ? Adjust(identity, in.Normalized, in.AdjustBlack, in.AdjustWhite,
                                              in.AdjustSaturation, 0.0)
                                     : identity;
        Matrix blended = BlendColors(self, in.White, in.Black);
        blended.M[18] = in.Opacity * blended.M[18];
        if (in.Direct) return blended;
        float s0, s1, s2;
        if ((value & 0xFF00000000ull) == 0x100000000ull) {
            s0 = -0.25f;
            s1 = 0.25f;
            s2 = 1.5f;
        } else {
            const float low = std::bit_cast<float>(static_cast<std::uint32_t>(value));
            double d0 = 0.0;
            if (low >= 0.0f) {
                d0 = static_cast<double>(low);
                d0 = d0 > 1.0 ? 1.0 : d0;
            }
            const float weight = feature ? 0.25f : Bits(0x3E99999Au);
            const float rest = static_cast<float>(1.0 - d0);
            const float amount = static_cast<float>(d0);
            s0 = (amount * Bits(0xBE99999Au)) + (rest * Bits(0xBDCCCCCDu));
            s1 = (weight * amount) + (rest * Bits(0x3D4CCCCDu));
            s2 = (amount * 1.5f) + (rest * Bits(0x3F8CCCCDu));
        }
        if (saturation == 0.0f) {
            const float rest = 1.0f - lightness;
            const float offset = (lightness * s1) + (rest * s0);
            if (feature) return Adjust(IdentityWithOffset(offset), true, Bits(0x3DCCCCCDu), Bits(0x3F8A3D71u), s2, 0.0);
            return IdentityWithOffset(offset);
        }
        const double share = static_cast<double>(color.Opacity);
        Matrix mixed = IdentityWithOffset(light ? s0 : s1);
        Scale(mixed, 1.0 - share);
        Scale(blended, share);
        Add(mixed, blended);
        return mixed;
    };

    const ResolvedColor tint{color.Red, color.Green, color.Blue, 1.0f};

    // 0x195ebb378 / 0x195ebb3c8: a flag other than 1.
    const auto otherFlag = [&]() -> Matrix {
        const ResolvedColor derived = HSLToColor(hsl.Hue, saturation * Bits(0x3F99999Au), lightness * Bits(0x3F19999Au),
                                                 hsl.Opacity);
        const bool bit1 = (styleFlags & 2) != 0;
        return blend({tint, {derived.Red, derived.Green, derived.Blue, 1.0f}, bit1, bit1 ? Bits(0x3F19999Au) : 0.5f,
                      1.0f, bit1 ? 1.0f : 0.5f, 1.0f, false});
    };

    // 0x195ebb954: the value 4.
    const auto valueFour = [&]() -> Matrix {
        const float lifted = (lightness * Bits(0x3F333333u)) + Bits(0x3E19999Au);
        const ResolvedColor white = HSLToColor(hsl.Hue, saturation, lightness + Bits(0x3E19999Au), hsl.Opacity);
        const ResolvedColor black = HSLToColor(hsl.Hue, saturation, lifted, hsl.Opacity);
        return blend({{white.Red, white.Green, white.Blue, 1.0f}, {black.Red, black.Green, black.Blue, 1.0f}, false,
                      Bits(0x3E19999Au), Bits(0x3F666666u), 0.0f, opacity, true});
    };

    // 0x195ebb8e8: the value 2 and the values that fall to it.
    const auto valueTwo = [&]() -> Matrix {
        if (light) {
            const ResolvedColor black = HSLToColor(hsl.Hue, saturation, lightness * Bits(0x3EF33333u), hsl.Opacity);
            return blend({tint, {black.Red, black.Green, black.Blue, 1.0f}, false, 0.5f, 1.0f, 0.5f, opacity, true});
        }
        const ResolvedColor shade =
            ResolvedColorMix(ResolvedSRGB(0.0f, 0.0f, 0.0f, 1.0f), std::bit_cast<double>(0x3FEE666666666666ull), color);
        return blend({color, shade, false, 0.0f, 1.0f, 1.0f - color.Opacity, opacity, true});
    };

    // 0x195ebbb14: the value 1, and 0 when light.
    const auto valueOne = [&]() -> Matrix {
        const ResolvedColor black = HSLToColor(hsl.Hue, saturation * Bits(0x3F99999Au), lightness * Bits(0x3F19999Au),
                                               hsl.Opacity);
        return blend({tint, {black.Red, black.Green, black.Blue, 1.0f}, false, Bits(0x3E19999Au), 1.0f, 0.0f, opacity,
                      true});
    };

    // 0x195ebbcf4: the value 0 when dark.
    const auto valueZeroDark = [&]() -> Matrix {
        const ResolvedColor white = HSLToColor(hsl.Hue, saturation * Bits(0x3F733333u), lightness * Bits(0x3F8CCCCDu),
                                               hsl.Opacity);
        return blend({{white.Red, white.Green, white.Blue, 1.0f}, tint, false, Bits(0x3E19999Au), 0.75f, 0.0f, opacity,
                      true});
    };

    // 0x195ebb9dc: the half gain, mixed with the matrix along the tint when the feature is on.
    const auto halfGain = [&]() -> Matrix {
        const float amount = light ? Bits(0x3E99999Au) : 1.0f;
        const float lowered = light ? 0.5f : 0.0f;
        const float red = Encoded(color.Red) - lowered;
        const float green = Encoded(color.Green) - lowered;
        float blue = Encoded(color.Blue);
        if (light) blue = blue + -0.5f;
        Matrix base = HalfGain(red, green, blue, opacity);
        if (!feature) return base;
        Matrix along = Along(!light, {color.Red, color.Green, color.Blue, opacity}, amount, 0.5f);
        const float r = Encoded(color.Red);
        const float g = Encoded(color.Green);
        const float b = Encoded(color.Blue);
        const float upper = g <= b ? b : g;
        const float highest = r <= upper ? upper : r;
        double share = 0.0;
        if (highest > 0.0f) {
            float lowest = b < g ? b : g;
            lowest = lowest < r ? lowest : r;
            share = static_cast<double>((highest - lowest) / highest);
        }
        Scale(base, 1.0 - share);
        Scale(along, share);
        Add(base, along);
        return base;
    };

    if (flag != 1) return otherFlag();
    if (!styleBit0 && zeroValue) {
        // 0x195ebb110 (dark) and 0x195ebb194 (light): the identity adjusted.
        const Matrix identity = Identity();
        if (light) return withOpacity(Adjust(identity, true, Bits(0xBDCCCCCDu), Bits(0x3F666666u), Bits(0x3F333333u), 0.0));
        return withOpacity(Adjust(identity, true, Bits(0x3DCCCCCDu), Bits(0x3F8CCCCDu), Bits(0x3F333333u), 0.0));
    }
    // 0x195ebb21c
    if (half != 0 || value >= 2) {
        if (SignedLess(3, half, value)) {
            if (value == 4 && half == 0) return valueFour();
        } else if (value == 2 && half == 0) {
            return valueTwo();
        }
    }
    // 0x195ebb228
    if (saturation == 0.0f) {
        const Matrix identity = Identity();
        if (!feature) {
            // 0x195ebb5dc
            const float rest = 1.0f - lightness;
            const float black = (lightness * Bits(0x3F733333u)) + (rest * 0.0f);
            const float white = lightness + (rest * Bits(0x3DCCCCCDu));
            return withOpacity(Adjust(identity, true, black, white, 1.0f, 0.0));
        }
        // 0x195ebb234: tinted toward the gray, then burned and dodged by it.
        const ResolvedColor gray = ResolvedSRGB(lightness, lightness, lightness, 0.75f);
        const float rest = 1.0f - lightness;
        const float burnLevel = lightness + (rest * Bits(0x3F4CCCCDu));
        const ResolvedColor burn = ResolvedSRGB(burnLevel, burnLevel, burnLevel, 1.0f);
        const float dodgeLevel = (lightness * Bits(0x3E4CCCCDu)) + (rest * 0.0f);
        const ResolvedColor dodge = ResolvedSRGB(dodgeLevel, dodgeLevel, dodgeLevel, 1.0f);
        const Matrix tinted = Tint(identity, &gray.Red);
        const Matrix burned = Burn(tinted, &burn.Red);
        return withOpacity(Dodge(burned, &dodge.Red));
    }
    // 0x195ebb598
    if (SignedLess(2, half, value)) return value == 4 && half == 0 ? valueFour() : halfGain();
    if (zeroValue) return light ? valueOne() : valueZeroDark();
    if (value == 1 && half == 0) return valueOne();
    return valueTwo();
}

} // namespace Glassier::Material::Recipe
