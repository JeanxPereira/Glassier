#include <Glassier/Material/KeyFillHighlight.h>
#include "Material/Tint/TintDraw.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

namespace Glassier::Material::SdfEffect {

namespace {

//@own: a little-endian float store into the record's bytes
void Put(std::array<std::uint8_t, 160>& bytes, unsigned offset, float value)
{
    std::memcpy(bytes.data() + offset, &value, 4);
}

//@own: FCVT Hd, Sn (round to nearest even; a NaN stays quiet with its upper payload), the conversion the binary makes
std::uint16_t ToHalf(float value)
{
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    const std::uint32_t sign = (bits >> 16) & 0x8000u, magnitude = bits & 0x7FFFFFFFu;
    if (magnitude > 0x7F800000u) return std::uint16_t(sign | 0x7E00u | ((magnitude >> 13) & 0x3FFu));
    if (magnitude >= 0x477FF000u) return std::uint16_t(sign | 0x7C00u);  // rounds to 65520 or past: infinity
    // The value in units of the half's last place (2^-24 below 2^-14), rounded to nearest even.
    const int exponent = int(magnitude >> 23);
    const std::uint32_t mantissa = (magnitude & 0x7FFFFFu) | (exponent ? 0x800000u : 0u);
    const int shift = exponent < 113 ? 126 - exponent : 13;  // 113: the float exponent of 2^-14
    if (shift > 24) return std::uint16_t(sign);
    std::uint32_t q = mantissa >> shift;
    const std::uint32_t rest = mantissa & ((1u << shift) - 1u), half = 1u << (shift - 1);
    if (rest > half || (rest == half && (q & 1u))) ++q;
    if (exponent >= 113) q += std::uint32_t(exponent - 113) << 10;  // a rounding carry moves into the exponent
    return std::uint16_t(sign | q);
}

//@own: FCVTL, half to float (exact)
float FromHalf(std::uint16_t bits)
{
    const std::uint32_t sign = std::uint32_t(bits & 0x8000u) << 16, e = (bits >> 10) & 0x1Fu, m = bits & 0x3FFu;
    if (e == 0x1F) return std::bit_cast<float>(sign | 0x7F800000u | (m << 13));
    const float magnitude = e ? std::ldexp(float(m | 0x400u), int(e) - 25) : std::ldexp(float(m), -24);
    return sign ? -magnitude : magnitude;
}

//@own: the half comparison FCMP makes (a NaN equals nothing, +0 equals -0)
bool HalfEqual(std::uint16_t a, std::uint16_t b)
{
    const bool nan = ((a & 0x7C00u) == 0x7C00u && (a & 0x3FFu)) || ((b & 0x7C00u) == 0x7C00u && (b & 0x3FFu));
    return !nan && (a == b || ((a | b) & 0x7FFFu) == 0);
}

struct Lobes {
    float keyLimit, keyCos, keyAmount;
    float fillLimit, fillCos, fillAmount;
};

// emit_sdf_key_fill_highlight_simple's stores into the context (STP S0, S1 at +0xB0 ...): fragment shader 67, the
// arguments +176 .. +224, zeros +228 .. +236, colour 0 at +256 and colour 1 at +336.
//@re D QuartzCore __ZN2CA3OGLL34emit_sdf_key_fill_highlight_simpleERNS0_7ContextEfffNS_4Vec2IfEENS_4Vec4IfEEfffS4_S6_PNS0_7SurfaceEfPKNS0_5LayerEffb
EffectDraw SimpleDraw(const Lobes& l, std::array<float, 2> dir0, const std::array<float, 4>& colour0, std::array<float, 2> dir1,
                      const std::array<float, 4>& colour1, float g0, float g1, bool flag)
{
    EffectDraw d;
    d.textureFunction = 67;
    const float args[13] = {l.keyLimit, l.keyCos,  l.keyAmount, dir0[0], dir0[1], l.fillLimit,  l.fillCos,
                            l.fillAmount, dir1[0], dir1[1],     g1,      g0,      float(flag)};
    for (unsigned i = 0; i < 13; ++i) d.arguments[i] = args[i];
    for (unsigned i = 0; i < 4; ++i) {
        d.arguments[20 + i] = colour0[i];
        d.arguments[40 + i] = colour1[i];
    }
    return d;
}

}  // namespace

// 1 / amount - 2, in double (FDIV Dd, FADD Dd #-2.0), narrowed to float.
//@re D QuartzCore __ZN2CA3OGL7SDFNode5applyEfPPNS0_7SurfaceEPf
float AmountArgument(double amount)
{
    return float(1.0 / amount + -2.0);
}

// A colour of a record through the gstate's halves (skipped when all four are 0x3C00), to halves, colour matched and
// back to floats.
//@re D QuartzCore __ZN2CA3OGL7SDFNode5applyEfPPNS0_7SurfaceEPf
std::array<float, 4> DrawnColour(std::array<float, 4> c, float headroom, const std::array<std::uint16_t, 4>& modulation,
                                 const std::function<std::array<std::uint16_t, 4>(std::array<std::uint16_t, 4>, float)>& colorMatch)
{
    if (modulation != std::array<std::uint16_t, 4>{0x3C00, 0x3C00, 0x3C00, 0x3C00})
        for (unsigned i = 0; i < 4; ++i) c[i] = FromHalf(modulation[i]) * c[i];
    std::array<std::uint16_t, 4> halves{};
    for (unsigned i = 0; i < 4; ++i) halves[i] = ToHalf(1.0f * c[i]);
    halves = colorMatch(halves, headroom);
    for (unsigned i = 0; i < 4; ++i) c[i] = FromHalf(halves[i]);
    return c;
}

//@own: a little-endian float load from the record's bytes
float KeyFillHighlightRecord::Float(unsigned offset) const
{
    float v;
    std::memcpy(&v, bytes.data() + offset, 4);
    return v;
}

//@re D QuartzCore -[CASDFKeyFillHighlightEffect configureLayer:transaction:]
KeyFillHighlightRecord ConfigureLayer(const KeyFillHighlightValues& v)
{
    KeyFillHighlightRecord r;
    const RenderColor key = v.keyColor.value_or(RenderColor{});
    const RenderColor fill = v.fillColor.value_or(key);
    for (unsigned i = 0; i < 4; ++i) {
        Put(r.bytes, 24 + 4 * i, key.rgba[i]);
        Put(r.bytes, 60 + 4 * i, fill.rgba[i]);
    }
    Put(r.bytes, 40, key.headroom);
    Put(r.bytes, 76, fill.headroom);
    const double floats[] = {v.keyHeightScale,  v.keyHeightOffset,    v.keySpreadScale,     v.keySpreadOffset,
                             v.fillHeightScale, v.fillHeightOffset,   v.fillSpreadScale,    v.fillSpreadOffset,
                             v.keyHeight,       v.keyAngle,           v.keySpread,          v.keyAmount,
                             v.fillHeight,      v.fillAngle,          v.fillSpread,         v.fillAmount,
                             v.diffuseHeightScale, v.diffuseAmountScale, v.diffuseSpreadScale, v.curvature};
    for (unsigned i = 0; i < 4; ++i) Put(r.bytes, 44 + 4 * i, float(floats[i]));
    for (unsigned i = 4; i < 20; ++i) Put(r.bytes, 80 + 4 * (i - 4), float(floats[i]));
    r.bytes[144] = v.global;
    r.bytes[152] = 8;
    return r;
}

//@re D QuartzCore __ZN2CA3OGL7SDFNode5applyEfPPNS0_7SurfaceEPf
std::vector<EffectDraw> KeyFillHighlightDraws(const KeyFillHighlightRecord& r, const KeyFillHighlightContext& context)
{
    if (r.bytes[144] == 1)
        throw std::logic_error("SDFNode::apply: a global key/fill highlight reads the update's light and the node's rotation (seam)");
    if (!context.colorMatch) throw std::logic_error("SDFNode::apply: colormatched_layer_color is a seam the caller provides");
    const auto F = [&](unsigned offset) { return r.Float(offset); };
    const std::array<float, 4> colour0 = DrawnColour({r.Float(24), r.Float(24 + 4), r.Float(24 + 8), r.Float(24 + 12)}, F(40), context.modulation, context.colorMatch);
    const std::array<float, 4> colour1 = DrawnColour({r.Float(60), r.Float(60 + 4), r.Float(60 + 8), r.Float(60 + 12)}, F(76), context.modulation, context.colorMatch);

    const float keyLimit = std::fma(F(44), F(96), F(48));
    const float keySpread = std::fma(F(52), F(104), F(56));
    const float fillLimit = std::fma(F(80), F(112), F(84));
    const float fillSpread = std::fma(F(88), F(120), F(92));
    const float keyAmount = AmountArgument(double(F(108)));
    const float fillAmount = AmountArgument(double(F(124)));
    const float diffuseKeyLimit = F(128) * keyLimit;
    const float diffuseFillLimit = F(128) * fillLimit;
    const float keyCos = std::cos(keySpread);
    const float fillCos = std::cos(fillSpread);
    const float diffuseKeyCos = std::cos(F(136) * keySpread);
    const float diffuseFillCos = std::cos(fillSpread * F(136));
    const float keySin = std::sin(F(100)), keyCosAngle = std::cos(F(100));
    const float fillSin = std::sin(F(116)), fillCosAngle = std::cos(F(116));
    const std::array<float, 2> dir0{keySin, -keyCosAngle};
    const std::array<float, 2> dir1{fillSin, -fillCosAngle};
    const float g0 = context.effectOffset;
    const float g1 = F(140);
    const bool flag = context.drawsField;
    const Lobes lobes{keyLimit, keyCos, keyAmount, fillLimit, fillCos, fillAmount};

    if (diffuseKeyLimit == 0.0f && diffuseFillLimit == 0.0f) return {SimpleDraw(lobes, dir0, colour0, dir1, colour1, g0, g1, flag)};
    const float diffuseKeyAmount = AmountArgument(double(F(132) * F(108)));
    const float diffuseFillAmount = AmountArgument(double(F(124) * F(132)));
    if (std::fabs(fillSin + keySin) >= 0.0001f || std::fabs(-keyCosAngle - fillCosAngle) >= 0.0001f) {
        const Lobes diffuse{diffuseKeyLimit, diffuseKeyCos, diffuseKeyAmount, diffuseFillLimit, diffuseFillCos, diffuseFillAmount};
        return {SimpleDraw(lobes, dir0, colour0, dir1, colour1, g0, g1, flag),
                SimpleDraw(diffuse, dir0, colour0, dir1, colour1, g0, 1.0f, flag)};
    }
    EffectDraw d;
    d.textureFunction = 68;
    const float args[20] = {keyLimit,        keyCos,         keyAmount,         dir0[0],          dir0[1],
                            fillLimit,       fillCos,        fillAmount,        dir1[0],          dir1[1],
                            g1,              g0,             diffuseKeyLimit,   diffuseKeyCos,    diffuseKeyAmount,
                            diffuseFillLimit, diffuseFillCos, diffuseFillAmount, float(flag),     0.0f};
    for (unsigned i = 0; i < 20; ++i) d.arguments[i] = args[i];
    for (unsigned i = 0; i < 4; ++i) {
        d.arguments[20 + i] = colour0[i];
        d.arguments[40 + i] = colour1[i];
    }
    return {d};
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext28encode_uniform_function_argsERPvPbRKNS1_14FragmentShader4SpecERN1X11DebugStreamE
void EncodeUniformFunctionArgs(const std::array<float, 60>& arguments, std::uint8_t textureFunction, std::uint8_t*& destination,
                               bool& changed)
{
    // texture_function_info (0x18e105be4) +1: the descriptors of 67 (0xa4 0x8c 0x8c), 68 (0xac 0x8c 0x8c) and 53
    // (0xac 0x89 0x89, entry 0x18e105d8c); bit 7 half, bits 3..6 the count, bits 0..2 the width; a descriptor with no
    // count ends the list.
    // 60 (0x8c 0x8c, entry 0x18e105dc4); 61's first descriptor is a float4 (0x0c): Tint::EncodeSdfGradientFunctionArgs.
    if (textureFunction == 61) {
        Tint::EncodeSdfGradientFunctionArgs(arguments, destination, changed);
        return;
    }
    std::uint8_t descriptors[5] = {};
    // The colour matrices 18 to 25: one argument of three half4 (0x9c) or five (0xac), bytes 1 of entries 0x18e105c74 on.
    if (textureFunction >= 18 && textureFunction <= 25) {
        descriptors[0] = textureFunction == 21 || textureFunction == 22 || textureFunction == 25 ? 0xac : 0x9c;
    } else if (textureFunction == 67) descriptors[0] = 0xa4;
    else if (textureFunction >= 63 && textureFunction <= 65) descriptors[0] = 0x8c;   // the shadows (0x8c 0x8c), the one lobe (three)
    else if (textureFunction == 68 || textureFunction == 53) descriptors[0] = 0xac;
    else if (textureFunction == 60) descriptors[0] = 0x8c;
    else if (textureFunction == 62) descriptors[0] = 0x9c;   // the contour gradient (entry 0x18e105dd4: 0x9c 0x8c 0x8c)
    else throw std::logic_error("encode_uniform_function_args: texture_function_info entry not read");
    if (textureFunction < 18 || textureFunction > 25) {
        descriptors[1] = textureFunction == 53 ? 0x89 : 0x8c;
        descriptors[2] = textureFunction == 53 ? 0x89 : textureFunction == 60 || textureFunction == 63 || textureFunction == 64 ? 0x00 : 0x8c;
    }
    for (unsigned d = 0; d < 5; ++d) {
        const std::uint8_t descriptor = descriptors[d];
        if ((descriptor & 0x78) == 0) return;
        const unsigned width = descriptor & 7, count = ((descriptor >> 3) & 0xF) * width;
        const std::uintptr_t align = 2 * width;
        auto* out = reinterpret_cast<std::uint8_t*>((reinterpret_cast<std::uintptr_t>(destination) + align - 1) / align * align);
        for (unsigned i = 0; i < count; ++i) {
            const std::uint16_t h = ToHalf(arguments[20 * d + i]);
            std::uint16_t old;
            std::memcpy(&old, out + 2 * i, 2);
            if (!HalfEqual(old, h)) {
                std::memcpy(out + 2 * i, &h, 2);
                changed = true;
            }
        }
        destination = out + 2 * count;
    }
}

// v4 = the halfword of blend_function_info (0x18e106024) at 3 * blend: (v4 & 0xE) == 0 writes nothing; bit 1 takes the
// draw state's +288..+319 (eight floats, the other sixteen zero), else bit 3 the 24 floats at *(draw state +280), else
// bit 2 the +288 dword alone (the other 23 zero); each FCVT to a half and stored where the half there compares unequal
// (`changed` = 1); the pointer is aligned up to 8, then 48 bytes past it. The flags words, read from the table's 192
// bytes: 0x8 for 42 and 43; 0x2 for 44..49 and 62; 0x4 for 58 and 59; no bit of 0xE elsewhere.
//@re D QuartzCore __ZN2CA3OGL12MetalContext24encode_uniform_blend_argERKNS1_14FragmentShader4SpecERPvPbRN1X11DebugStreamE
void EncodeUniformBlendArg(std::uint8_t blend, const std::array<float, 24>& record, std::uint8_t*& destination, bool& changed,
                           const std::array<float, 8>& state)
{
    const unsigned b = blend & 0x3Fu;
    unsigned flags = 0;
    if (b == 42 || b == 43) flags = 0x8;
    else if ((b >= 44 && b <= 49) || b == 62) flags = 0x2;
    else if (b == 58 || b == 59) flags = 0x4;
    auto* out = reinterpret_cast<std::uint8_t*>((reinterpret_cast<std::uintptr_t>(destination) + 7) / 8 * 8);
    std::array<float, 24> local {};
    if ((flags & 0x2) != 0) std::copy(state.begin(), state.end(), local.begin());
    else if ((flags & 0x8) != 0) local = record;
    else if ((flags & 0x4) != 0) local[0] = state[0];
    if ((flags & 0xE) != 0) {
        for (unsigned i = 0; i < 24; ++i) {
            const std::uint16_t h = ToHalf(local[i]);
            std::uint16_t old;
            std::memcpy(&old, out + 2 * i, 2);
            if (!HalfEqual(old, h)) {
                std::memcpy(out + 2 * i, &h, 2);
                changed = true;
            }
        }
    }
    destination = out + 48;
}

}  // namespace Glassier::Material::SdfEffect
