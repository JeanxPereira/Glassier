// What the `_lph` glass kernels of QuartzCore's default.metallib share: they compute in `half`, so the GLSL does too, with
// the 16-bit arithmetic types (GL_EXT_shader_explicit_arithmetic_types_float16: float16_t, f16vec2/3/4). A `fptrunc float to
// half` of the IR is `float16_t(x)` here, a `fpext` is `float(x)`, and every `half` operation of the IR is the same operation
// on 16-bit operands, so it rounds to binary16 where the IR rounds -- there is no emulation. The includer opens the file
// with `#version 450` and three #extension lines (GL_EXT_shader_explicit_arithmetic_types_float16,
// GL_EXT_shader_16bit_storage, GL_EXT_spirv_intrinsics); they must precede every declaration, so they are in the .frag files,
// not here.
//
// A texture of the kernels is `texture2d<half>`: a sample returns `half4`, which is the sampler's float result narrowed
// (`air.sample_texture_2d.v4f16`).
//
// A half literal is written as the exact decimal of its binary16: glslang truncates one that is not (5.605460e-01hf is 0.56005859375).
//
// The Platform device enables shaderFloat16 and storageBuffer16BitAccess for this, and is chosen for shaderRoundingModeRTEFloat16
// (GpuDevice requires it).

#ifndef GLASS_HALF_GLSL
#define GLASS_HALF_GLSL

// Metal's `half` rounds to nearest even in every operation and conversion. Vulkan leaves the rounding of 16-bit
// operations to the implementation unless the shader asks (SPV_KHR_float_controls), and a driver may truncate some of them,
// which biases every result low by a fraction of a unit in the last place. The execution mode `RoundingModeRTE` for 16-bit
// floats (4462, width 16) under the capability RoundingModeRTE (4467) is the shader's request; the device must report
// shaderRoundingModeRTEFloat16 (GpuDevice requires it), and TestKernelParity's bias check fails
// without this line.
spirv_execution_mode(capabilities = [4467], 4462, 16);

// `half 0xH068E`: the epsilon the kernels use for every "not zero" test, 9.99999975e-05 narrowed to half.
const float16_t kEpsilon = 0.00010001659393310547hf;

// `air.mix.*`: Metal's mix is x + (y - x) * a (the Metal Shading Language spec's definition), not GLSL's x (1 - a) + y a; the
// two round differently, in half by an ulp or two. The overloads are the float, half and the half vectors the kernels use.
//@own: air.mix as Metal defines it (x + (y - x) a), for the operand types the kernels use
float mix_air(float x, float y, float a)
{
    return x + (y - x) * a;
}

//@own: air.mix as Metal defines it (x + (y - x) a), for the operand types the kernels use
float16_t mix_air(float16_t x, float16_t y, float16_t a)
{
    return x + (y - x) * a;
}

//@own: air.mix as Metal defines it (x + (y - x) a), for the operand types the kernels use
f16vec2 mix_air(f16vec2 x, f16vec2 y, f16vec2 a)
{
    return x + (y - x) * a;
}

//@own: air.mix as Metal defines it (x + (y - x) a), for the operand types the kernels use
f16vec3 mix_air(f16vec3 x, f16vec3 y, f16vec3 a)
{
    return x + (y - x) * a;
}

//@own: air.mix as Metal defines it (x + (y - x) a), for the operand types the kernels use
f16vec4 mix_air(f16vec4 x, f16vec4 y, f16vec4 a)
{
    return x + (y - x) * a;
}

// `air.saturate.f16`.
//@own: air.saturate.f16
float16_t saturate_half(float16_t x)
{
    return clamp(x, 0.0hf, 1.0hf);
}

// `air.fwidth.f16`. SPIR-V derivatives are 32-bit (OpFwidthFine on a half fails validation), so the difference is taken on
// the value widened to float -- exact for two halves -- and narrowed back to half; the GPU's own half derivative rounds the
// same difference once.
//@own: air.fwidth.f16, taken on the value widened to float (SPIR-V derivatives are 32-bit)
float16_t fwidth_half(float16_t x)
{
    return float16_t(fwidthFine(float(x)));
}

// `air.sample_texture_2d.v4f16` with the implicit LOD (has_lod false).
//@own: air.sample_texture_2d.v4f16 at the implicit level of detail
f16vec4 sample_half4(sampler2D t, vec2 uv)
{
    return f16vec4(texture(t, uv));
}

// `air.sample_texture_2d.v4f16` at an explicit level (has_lod true); `lod` is the half the IR widens to a float.
//@own: air.sample_texture_2d.v4f16 at an explicit level
f16vec4 sample_half4_level(sampler2D t, vec2 uv, float16_t lod)
{
    return f16vec4(textureLod(t, uv, float(lod)));
}

// The mip level of a blur radius: radii under 2 become r / 2 + 1 (computed in float, narrowed to half), then `log2` and
// `fmax(0, .)` in half. The IR inlines this at every blurred sample, and in `aberrate_texture` as its first lines; Apple's
// source name is not in the binary.
//@re D QuartzCore _Z16aberrate_textureN5metal9texture2dIDhLNS_6accessE0ELNS_16memory_coherenceE0EvEEDv2_fS4_bbDhDv2_Dh
float16_t blur_adjusted_radius(float16_t radius)
{
    float16_t narrowed = float16_t(float(radius) * 0.5 + 1.0);
    return radius < 2.0hf ? narrowed : radius;
}

//@re D QuartzCore _Z16aberrate_textureN5metal9texture2dIDhLNS_6accessE0ELNS_16memory_coherenceE0EvEEDv2_fS4_bbDhDv2_Dh
float16_t blur_lod(float16_t radius)
{
    return max(0.0hf, log2(blur_adjusted_radius(radius)));
}

// Clears what is within rounding noise of zero: `select(fabs(x) < eps, 0, x)`, the three-lane form the IR has after every
// division by alpha.
//@re D QuartzCore _Z21glass_background_baseILb1ELb1ELb1EEDv4_DhDv2_fDv2_DhS2_DhDhS1_DhDhN5metal9texture2dIDhLNS3_6accessE0ELNS3_16memory_coherenceE0EvEERU11MTLconstantK23GlassBackgroundUniformsRU11MTLconstantK26GlassBackgroundUniformsExtRU11MTLconstantKDh
f16vec3 flush_to_zero(f16vec3 c)
{
    f16vec3 a = abs(c);
    return f16vec3(a.x < kEpsilon ? 0.0hf : c.x, a.y < kEpsilon ? 0.0hf : c.y, a.z < kEpsilon ? 0.0hf : c.z);
}

#endif
