// Floats stored as the texels of a surface's format on the GPU (GlassStoreTexels.comp, for Render::Contents) compute what the CPU's
// StoreTexels computed, bit for bit. No Apple kernel is behind these functions; they are the CPU's own arithmetic moved, so every
// operation is the CPU's operation in its order.
//
// What makes the GPU's results the CPU's: every arithmetic result is `precise` (SPIR-V NoContraction: no multiply and add
// fused, which the CPU, built for x86-64 without FMA, never fuses), 32-bit floats keep their denormals (DenormPreserve), their
// signed zeros, infinities and NaNs (SignedZeroInfNanPreserve) and round to nearest even (RoundingModeRTE); a single add,
// subtract or multiply is then correctly rounded, as SSE's is. No division is computed: a texel is read through a table of
// the CPU's own quotients (the decode table), and a NaN test reads the bits. The includer opens the file with `#version 450`
// and `#extension GL_EXT_spirv_intrinsics : require`.

#ifndef GLASS_TEXELS_GLSL
#define GLASS_TEXELS_GLSL

// The float controls (SPV_KHR_float_controls, core in SPIR-V 1.4): capability DenormPreserve (4464) with execution mode
// DenormPreserve (4459), SignedZeroInfNanPreserve (4466) with 4461, RoundingModeRTE (4467) with 4462, each for width 32. The
// device must report shaderDenormPreserveFloat32, shaderSignedZeroInfNanPreserveFloat32 and shaderRoundingModeRTEFloat32
// (GpuDevice requires them).
spirv_execution_mode(capabilities = [4464], 4459, 32);
spirv_execution_mode(capabilities = [4466], 4461, 32);
spirv_execution_mode(capabilities = [4467], 4462, 32);

// The formats a glass surface takes (Platform::VulkanFormatOf): BGRA8Unorm, RGBA16Unorm, RGBA16Float.
const uint kTexelBgra8 = 0u;
const uint kTexelUnorm16 = 1u;
const uint kTexelHalf = 2u;

//@own: whether a float's bits are a NaN's (no comparison the compiler could fold)
bool IsNanBits(float v)
{
    return (floatBitsToUint(v) & 0x7FFFFFFFu) > 0x7F800000u;
}

// std::clamp(v, 0, 1) as written out: v < 0 ? 0 : (1 < v ? 1 : v); a NaN and -0 are
// kept.
//@own: a value clamped to [0, 1] as std::clamp clamps it
float Clamp01(float v)
{
    const float low = v < 0.0 ? 0.0 : v;
    return 1.0 < low ? 1.0 : low;
}

// StoreTexels' unorm: RoundToEven(std::clamp(isnan(v) ? 0 : v, 0, 1) * scale), the product correctly rounded and rounded to
// the nearest integer, ties to even (RoundToEven's (v + 2^23) - 2^23 for a value of [0, 2^23)).
//@own: a channel as StoreTexels stores it into an unorm texel
uint UnormOf(float v, float scale)
{
    const float c = Clamp01(IsNanBits(v) ? 0.0 : v);
    precise const float product = c * scale;
    return uint(roundEven(product));
}

// A float's half in integers: a NaN keeps its sign and becomes the quiet NaN 0x7E00, past 65504
// infinity, below the least normal half a denormal rounded to nearest even, under half the least denormal zero.
//@own: a float's binary16, rounded to nearest even, as HalfOf makes it
uint HalfBitsOfWord(uint f)
{
    const uint sign = (f >> 16) & 0x8000u;
    const uint magnitude = f & 0x7FFFFFFFu;
    if (magnitude >= 0x7F800000u) return sign | 0x7C00u | (magnitude > 0x7F800000u ? 0x200u : 0u);
    if (magnitude >= 0x477FF000u) return sign | 0x7C00u;
    if (magnitude < 0x38800000u) {
        if (magnitude < 0x33000000u) return sign;
        const uint mantissa = (magnitude & 0x7FFFFFu) | 0x800000u;
        const uint shift = 126u - (magnitude >> 23);
        const uint kept = mantissa >> shift;
        const uint rest = mantissa & ((1u << shift) - 1u);
        const uint middle = 1u << (shift - 1u);
        const uint rounded = kept + ((rest > middle || (rest == middle && (kept & 1u) != 0u)) ? 1u : 0u);
        return sign | rounded;
    }
    const uint biased = magnitude - 0x38000000u;
    const uint kept = biased >> 13;
    const uint rest = biased & 0x1FFFu;
    const uint rounded = kept + ((rest > 0x1000u || (rest == 0x1000u && (kept & 1u) != 0u)) ? 1u : 0u);
    return sign | rounded;
}

//@own: a float's binary16 from the float, as HalfOf makes it (HalfBitsOfWord of its bits)
uint HalfBitsOf(float value)
{
    return HalfBitsOfWord(floatBitsToUint(value));
}

// A pixel's texel words as StoreTexels writes them: BGRA8Unorm one word (B, G, R, A from the low byte up), a 16-bit format
// two (R and G, then B and A, each the low half first).
//@own: RGBA floats as the format's texel words (word 1 unused for BGRA8)
uvec2 TexelOf(uint format, vec4 rgba)
{
    if (format == kTexelBgra8)
        return uvec2(UnormOf(rgba.b, 255.0) | (UnormOf(rgba.g, 255.0) << 8) | (UnormOf(rgba.r, 255.0) << 16) |
                         (UnormOf(rgba.a, 255.0) << 24),
                     0u);
    if (format == kTexelUnorm16)
        return uvec2(UnormOf(rgba.r, 65535.0) | (UnormOf(rgba.g, 65535.0) << 16),
                     UnormOf(rgba.b, 65535.0) | (UnormOf(rgba.a, 65535.0) << 16));
    return uvec2(HalfBitsOf(rgba.r) | (HalfBitsOf(rgba.g) << 16), HalfBitsOf(rgba.b) | (HalfBitsOf(rgba.a) << 16));
}

#endif
