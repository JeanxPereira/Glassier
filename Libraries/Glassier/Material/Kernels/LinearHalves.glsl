// The present's conversion on the GPU (Platform::GpuLinearHalves): a pixel of the window's premultiplied, sRGB-encoded RGBA
// floats made the linear premultiplied half floats the compositor shows, as the CPU's ToHalfFloatLinearPremultiplied makes
// them (Material/ImageOps.cpp), bit for bit. No Apple kernel is behind these functions; they are the CPU's own arithmetic
// moved, every operation the CPU's in its order:
//   alpha = s[3]; if alpha > 0, d[c] = DecodeSrgb(s[c] / alpha) * alpha for c < 3, else 0; d[3] = alpha; each made a half
//   (ToHalf, GlassTexels.glsl's HalfBitsOfWord). DecodeSrgb(v) = v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f).
// What makes the results the CPU's:
//   - A division is SSE's divss computed in integers: correctly rounded to nearest even, subnormals kept, and a NaN made as
//     SSE makes it (the first operand's quieted, else the second's, else the default NaN 0xFFC00000 for 0/0 and inf/inf).
//   - An add and a multiply are the GPU's `precise` operation under the float controls (GlassTexels.glsl: correctly rounded,
//     denormals, signed zeros and infinities kept) with SSE's NaN made explicitly (a NaN operand quieted, else the default
//     NaN), as only the NaN's bits are not the hardware's to give.
//   - powf is the UCRT's (ucrtbase.dll, the CPU's std::pow(float, float)), which is not correctly rounded: the GPU computes
//     x^2.4f in pairs of floats (PowSeries: ln by the atanh series, 2^f by the exponential series), rounded once to a float,
//     and where the UCRT's result is the next float above or below (40612 of the 1.1 billion floats the decode can reach,
//     Material::SrgbPowExceptions) takes the UCRT's. A pair is made of adds and multiplies of floats alone, correctly rounded
//     by the same float controls and never fused, and its quotients are DivideWords': every device gives the same bits, and
//     none needs 64-bit floats, which many integrated GPUs lack. Every such float went through this kernel and
//     the UCRT, bit for bit, when the table was made; a change to PowSeries needs that comparison again.
// The includer opens the file with `#version 450` and `#extension GL_EXT_spirv_intrinsics : require`.

#ifndef LINEAR_HALVES_GLSL
#define LINEAR_HALVES_GLSL

#include "GlassTexels.glsl"

// The exceptions: one word per float x whose UCRT powf(x, 2.4f) is not PowSeries(x): x's bits in bits 0..30 (x is
// positive), bit 31 set when the UCRT's result is the float above, clear when it is the float below; sorted by x.
layout(std430, binding = 1) readonly buffer PowExceptions { uint exceptions[]; };

const uint kDefaultNan = 0xFFC00000u;   // SSE's QNaN floating-point indefinite

//@own: whether a float's bits are a NaN's
bool NanWord(uint f)
{
    return (f & 0x7FFFFFFFu) > 0x7F800000u;
}

// SSE's divss of two floats' bits: the quotient correctly rounded to nearest even (the significands divided bit by bit, the
// remainder the sticky bit), a subnormal operand normalized and a subnormal quotient rounded at its own place; NaNs and
// the special quotients as SSE makes them (MXCSR's default: no flush to zero, no denormals as zero, exceptions masked).
//@own: a / b as SSE divides them, in integers
uint DivideWords(uint a, uint b)
{
    if (NanWord(a)) return a | 0x400000u;
    if (NanWord(b)) return b | 0x400000u;
    const uint sign = (a ^ b) & 0x80000000u;
    const uint ma = a & 0x7FFFFFFFu, mb = b & 0x7FFFFFFFu;
    const bool infA = ma == 0x7F800000u, infB = mb == 0x7F800000u;
    if ((infA && infB) || (ma == 0u && mb == 0u)) return kDefaultNan;
    if (infA || mb == 0u) return sign | 0x7F800000u;
    if (infB || ma == 0u) return sign;
    // The significands with their leading one at bit 23 and their exponents (a subnormal's normalized).
    int ea = int(ma >> 23), eb = int(mb >> 23);
    uint fa = ma & 0x7FFFFFu, fb = mb & 0x7FFFFFu;
    if (ea == 0) {
        const int shift = 23 - findMSB(fa);
        fa <<= uint(shift);
        ea = 1 - shift;
    } else {
        fa |= 0x800000u;
    }
    if (eb == 0) {
        const int shift = 23 - findMSB(fb);
        fb <<= uint(shift);
        eb = 1 - shift;
    } else {
        fb |= 0x800000u;
    }
    // The quotient's biased exponent when fa / fb is in [1, 2).
    int e = ea - eb + 127;
    if (fa < fb) {
        fa <<= 1;
        e -= 1;
    }
    // 26 quotient bits (the leading one at bit 25), the remainder's last value the sticky.
    uint q = 0u;
    uint r = fa;
    for (int i = 0; i < 26; ++i) {
        q <<= 1;
        if (r >= fb) {
            r -= fb;
            q |= 1u;
        }
        r <<= 1;
    }
    if (e >= 255) return sign | 0x7F800000u;
    // A normal quotient keeps 24 bits; a subnormal one (e < 1) 1 - e fewer, its exponent field 0.
    const int drop = e >= 1 ? 2 : 2 + (1 - e);
    if (drop > 26) return sign;
    const uint kept = q >> uint(drop);
    const uint guard = (q >> uint(drop - 1)) & 1u;
    const bool sticky = (q & ((1u << uint(drop - 1)) - 1u)) != 0u || r != 0u;
    // Composed as the exponent field (e - 1 for a normal, its leading one adding the one) plus the kept bits: a carry of the
    // rounding moves the exponent, past the largest float to infinity, the largest subnormal to the least normal.
    const uint field = e >= 1 ? (uint(e - 1) << 23) + kept : kept;
    const uint rounded = field + ((guard != 0u && (sticky || (kept & 1u) != 0u)) ? 1u : 0u);
    return sign | rounded;
}

//@own: a * b as SSE multiplies them: the GPU's correctly rounded product, SSE's NaN
uint MultiplyWords(uint a, uint b)
{
    if (NanWord(a)) return a | 0x400000u;
    if (NanWord(b)) return b | 0x400000u;
    precise const float product = uintBitsToFloat(a) * uintBitsToFloat(b);
    const uint p = floatBitsToUint(product);
    return NanWord(p) ? kDefaultNan : p;
}

//@own: a + b as SSE adds them: the GPU's correctly rounded sum, SSE's NaN
uint AddWords(uint a, uint b)
{
    if (NanWord(a)) return a | 0x400000u;
    if (NanWord(b)) return b | 0x400000u;
    precise const float sum = uintBitsToFloat(a) + uintBitsToFloat(b);
    const uint s = floatBitsToUint(sum);
    return NanWord(s) ? kDefaultNan : s;
}

// A number as the unevaluated sum of two floats, x the nearest float to it and y what is left: some 48 bits.

//@own: the sum of two floats, the first the larger, as a pair (Dekker)
vec2 PairOfOrdered(float a, float b)
{
    precise const float s = a + b;
    precise const float rest = b - (s - a);
    return vec2(s, rest);
}

//@own: the exact sum of two floats as a pair (Knuth)
vec2 PairOfSum(float a, float b)
{
    precise const float s = a + b;
    precise const float bb = s - a;
    precise const float rest = (a - (s - bb)) + (b - bb);
    return vec2(s, rest);
}

//@own: the exact product of two floats as a pair (Dekker, each split at its twelfth bit)
vec2 PairOfProduct(float a, float b)
{
    precise const float p = a * b;
    precise const float ta = 4097.0 * a;
    precise const float ah = ta - (ta - a);
    precise const float al = a - ah;
    precise const float tb = 4097.0 * b;
    precise const float bh = tb - (tb - b);
    precise const float bl = b - bh;
    precise const float rest = ((ah * bh - p) + ah * bl + al * bh) + al * bl;
    return vec2(p, rest);
}

//@own: the product of two pairs
vec2 PairMultiply(vec2 a, vec2 b)
{
    const vec2 p = PairOfProduct(a.x, b.x);
    precise const float rest = p.y + (a.x * b.y + a.y * b.x);
    return PairOfOrdered(p.x, rest);
}

//@own: the sum of two pairs
vec2 PairAdd(vec2 a, vec2 b)
{
    const vec2 s = PairOfSum(a.x, b.x);
    const vec2 t = PairOfSum(a.y, b.y);
    precise const float first = s.y + t.x;
    const vec2 r = PairOfOrdered(s.x, first);
    precise const float second = r.y + t.y;
    return PairOfOrdered(r.x, second);
}

//@own: a pair from its floats' bits
vec2 PairOf(uvec2 words)
{
    return uintBitsToFloat(words);
}

// x^2.4f for a positive normal float x, in pairs, rounded once to a float: x = m 2^e with m in [sqrt(1/2), sqrt(2)];
// ln m = 2s (1 + s^2/3 + ... + s^18/19), s = (m - 1)/(m + 1); 2.4f log2 x = 2.4f e + ln m (2.4f/ln 2) split at the nearest
// integer n (2.4f e is exact) and again at k, |g| <= 1/2; 2^g = e^(g ln 2) by its series to the 12th power. The terms of high
// power weigh so little that a float holds them. The constants are the pairs nearest their values, given by their bits.
//@own: x^2.4f in pairs of floats, rounded to a float
float PowSeries(uint x)
{
    int e = int(x >> 23) - 127;
    precise float m = uintBitsToFloat((x & 0x7FFFFFu) | 0x3F800000u);
    if (m > 1.41421354) {
        m = m * 0.5;
        e = e + 1;
    }
    precise const float numerator = m - 1.0;
    const vec2 denominator = PairOfSum(m, 1.0);
    const uint d = floatBitsToUint(denominator.x);
    const float quotient = uintBitsToFloat(DivideWords(floatBitsToUint(numerator), d));
    const vec2 back = PairOfProduct(quotient, denominator.x);
    precise const float left = ((numerator - back.x) - back.y) - quotient * denominator.y;
    const vec2 s = PairOfOrdered(quotient, uintBitsToFloat(DivideWords(floatBitsToUint(left), d)));
    const vec2 z = PairMultiply(s, s);
    const uint logHigh[5] = uint[5](0x3D579436u, 0x3D70F0F1u, 0x3D888889u, 0x3D9D89D9u, 0x3DBA2E8Cu);
    precise float series = uintBitsToFloat(logHigh[0]);
    for (int i = 1; i < 5; ++i) series = series * z.x + uintBitsToFloat(logHigh[i]);
    const uvec2 logLow[5] = uvec2[5](uvec2(0x3DE38E39u, 0xB0638E39u), uvec2(0x3E124925u, 0xB1DB6DB7u), uvec2(0x3E4CCCCDu, 0xB14CCCCDu),
                                     uvec2(0x3EAAAAABu, 0xB22AAAABu), uvec2(0x3F800000u, 0x00000000u));
    vec2 p = vec2(series, 0.0);
    for (int i = 0; i < 5; ++i) p = PairAdd(PairMultiply(p, z), PairOf(logLow[i]));
    const vec2 t = PairMultiply(PairMultiply(2.0 * s, p), PairOf(uvec2(0x405D9914u, 0x33BDED65u)));
    const vec2 y = PairOfProduct(2.4, float(e));
    const float n = roundEven(y.x);
    precise const float fraction = y.x - n;
    vec2 g = PairAdd(PairOfSum(fraction, y.y), t);
    const float k = roundEven(g.x);
    precise const float within = g.x - k;
    g = PairOfSum(within, g.y);
    const vec2 h = PairMultiply(g, PairOf(uvec2(0x3F317218u, 0xB102E308u)));
    const uint expHigh[6] = uint[6](0x310F76C7u, 0x32D7322Bu, 0x3493F27Eu, 0x3638EF1Du, 0x37D00D01u, 0x39500D01u);
    series = uintBitsToFloat(expHigh[0]);
    for (int i = 1; i < 6; ++i) series = series * h.x + uintBitsToFloat(expHigh[i]);
    const uvec2 expLow[7] = uvec2[7](uvec2(0x3AB60B61u, 0xAE13E93Fu), uvec2(0x3C088889u, 0xAFEEEEEFu), uvec2(0x3D2AAAABu, 0xB0AAAAABu),
                                     uvec2(0x3E2AAAABu, 0xB1AAAAABu), uvec2(0x3F000000u, 0x00000000u), uvec2(0x3F800000u, 0x00000000u),
                                     uvec2(0x3F800000u, 0x00000000u));
    p = vec2(series, 0.0);
    for (int i = 0; i < 7; ++i) p = PairAdd(PairMultiply(p, h), PairOf(expLow[i]));
    // The power of two goes into the exponent field; past the largest float is infinity.
    const uint r = floatBitsToUint(p.x);
    const int exponent = int(r >> 23) + int(n + k);
    return uintBitsToFloat(exponent >= 255 ? 0x7F800000u : (r & 0x7FFFFFu) | (uint(exponent) << 23));
}

//@own: the UCRT's powf(x, 2.4f) for x the decode reaches (at least (nextafter(0.04045f) + 0.055f) / 1.055f, infinity, or a NaN)
uint PowWords(uint x)
{
    if (NanWord(x)) return x | 0x400000u;
    if (x == 0x7F800000u) return x;
    uint r = floatBitsToUint(PowSeries(x));
    // The exceptions, by x's bits.
    int low = 0, high = int(exceptions.length()) - 1;
    while (low <= high) {
        const int middle = (low + high) >> 1;
        const uint at = exceptions[middle] & 0x7FFFFFFFu;
        if (at == x) {
            r = (exceptions[middle] & 0x80000000u) != 0u ? r + 1u : r - 1u;
            break;
        }
        if (at < x) low = middle + 1;
        else high = middle - 1;
    }
    return r;
}

// DecodeSrgb's threshold, 0.04045f, and its constants.
const uint kSrgbThreshold = 0x3D25AEE6u;   // 0.04045f
const uint kSrgbLinearSlope = 0x414EB852u; // 12.92f
const uint kSrgbOffset = 0x3D6147AEu;      // 0.055f
const uint kSrgbScale = 0x3F870A3Du;       // 1.055f

//@own: whether a float's bits are at most 0.04045f's, as the CPU's ordered comparison finds (a NaN is not)
bool AtMostThreshold(uint v)
{
    if (NanWord(v)) return false;
    if ((v & 0x80000000u) != 0u) return true;   // a negative value or -0
    return v <= kSrgbThreshold;
}

//@own: the CPU's DecodeSrgb of a float's bits
uint DecodeWords(uint v)
{
    if (AtMostThreshold(v)) return DivideWords(v, kSrgbLinearSlope);
    return PowWords(DivideWords(AddWords(v, kSrgbOffset), kSrgbScale));
}

// A pixel's linear premultiplied halves as ToHalfFloatLinearPremultipliedPixels makes them: two words, R and G then B and A,
// each the low half first (the R16G16B16A16 texel's bytes).
//@own: one pixel's floats' bits made the present's half texel
uvec2 LinearHalfTexel(uvec4 s)
{
    const uint alpha = s.w;
    // alpha > 0.0f: positive, not zero, not a NaN.
    const bool positive = (alpha & 0x80000000u) == 0u && alpha != 0u && !NanWord(alpha);
    uint d[3] = uint[3](0u, 0u, 0u);
    if (positive) {
        for (int c = 0; c < 3; ++c) d[c] = MultiplyWords(DecodeWords(DivideWords(s[c], alpha)), alpha);
    }
    return uvec2(HalfBitsOfWord(d[0]) | (HalfBitsOfWord(d[1]) << 16), HalfBitsOfWord(d[2]) | (HalfBitsOfWord(alpha) << 16));
}

#endif
