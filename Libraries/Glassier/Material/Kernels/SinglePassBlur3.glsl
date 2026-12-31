// QuartzCore's single_pass_blur_3_lph (default.metallib, 26B131): four samples of `texture0` at `u.offset[0..3]` from
// `texcoord0`, at the implicit level of detail, summed, scaled by `u.weight[0].x`, divided by the alpha when `u.divide` is not
// zero, and the colour scaled by `edr_scale`. The arithmetic is in half where the IR's is (`fadd fast <4 x half>` and the
// rest); a sample of a texture2d<half> is the sampler's result narrowed to half.
//
// Bindings: a Metal index i is binding 32 + i for a buffer, 64 + i for a texture and 192 + i for a sampler: texture0 is
// texture(3) (67), sampler0 sampler(0) (192), u (NarrowBlurUniforms, 88 bytes) buffer(1) (33), edr_scale (a half) buffer(6) (38).
// SinglePassBlur3.frag is its Vulkan entry; the includer opens the file with #version 450 and its extension lines.

#ifndef SINGLE_PASS_BLUR_3_GLSL
#define SINGLE_PASS_BLUR_3_GLSL

// Metal's half rounds to nearest even in every operation; Vulkan leaves 16-bit rounding to the implementation unless the shader
// asks for RoundingModeRTE (execution mode 4462, width 16, capability 4467).
spirv_execution_mode(capabilities = [4467], 4462, 16);

layout(binding = 67) uniform texture2D texture0;
layout(binding = 192) uniform sampler sampler0;

// NarrowBlurUniforms, as the kernel's air.struct_type_info lays it out: float2 offset[8] at 0, half4 weight[2] at 64, half
// divide at 80; 88 bytes.
layout(std430, binding = 33) readonly buffer NarrowBlurUniforms
{
    layout(offset = 0) vec2 offset[8];
    layout(offset = 64) f16vec4 weight[2];
    layout(offset = 80) float16_t divide;
} u;

layout(std430, binding = 38) readonly buffer EdrScale
{
    float16_t edr_scale;
};


//@re D QuartzCore single_pass_blur_3_lph
f16vec4 single_pass_blur_3_lph(vec2 coordinate)
{
    f16vec4 tap0 = f16vec4(texture(sampler2D(texture0, sampler0), u.offset[0] + coordinate));
    f16vec4 tap1 = f16vec4(texture(sampler2D(texture0, sampler0), u.offset[1] + coordinate));
    f16vec4 tap2 = f16vec4(texture(sampler2D(texture0, sampler0), u.offset[2] + coordinate));
    f16vec4 tap3 = f16vec4(texture(sampler2D(texture0, sampler0), u.offset[3] + coordinate));
    f16vec4 sum = ((tap1 + tap0) + tap2) + tap3;
    sum = sum * f16vec4(u.weight[0].x);
    if (u.divide != 0.0hf)
        sum = sum / f16vec4(max(0.0010004043579101562hf, sum.w));
    return f16vec4(f16vec3(edr_scale) * sum.xyz, sum.w);
}

#endif
