// QuartzCore's downsample_4_frag_lph (default.metallib on 26B131, QuartzCore.default_mod160), texture function 27: four
// samples of `texture0` at `texcoord0 + u.offset[0..3]`, at level 0, each multiplied by its weight (`u.weight[0].xyzw`) and
// summed by fused multiply-adds in that order from zero; the colour (not the alpha) is then scaled by `edr_scale`. The
// arithmetic is in half where the IR's is (`air.fma.v4f16`).
//
// Bindings: a Metal index i is binding 32 + i for a buffer, 64 + i for a texture and 192 + i for a sampler: texture0 is
// texture(3) (67), sampler0 sampler(0) (192), u (DownsampleBlurUniforms, 80 bytes) buffer(1) (33), edr_scale (a half) buffer(6)
// (38). Downsample4.frag is its Vulkan entry; the includer opens the file with #version 450 and its extension lines.

#ifndef DOWNSAMPLE_4_GLSL
#define DOWNSAMPLE_4_GLSL

// Metal's half rounds to nearest even in every operation; Vulkan leaves 16-bit rounding to the implementation unless the shader
// asks for RoundingModeRTE (execution mode 4462, width 16, capability 4467).
spirv_execution_mode(capabilities = [4467], 4462, 16);

layout(binding = 67) uniform texture2D texture0;
layout(binding = 192) uniform sampler sampler0;

// DownsampleBlurUniforms, as the kernel's air.struct_type_info lays it out: float2 offset[8] at 0, half4 weight[2] at 64; 80
// bytes.
layout(std430, binding = 33) readonly buffer DownsampleBlurUniforms
{
    layout(offset = 0) vec2 offset[8];
    layout(offset = 64) f16vec4 weight[2];
} u;

layout(std430, binding = 38) readonly buffer EdrScale
{
    float16_t edr_scale;
};

//@re D QuartzCore downsample_4_frag_lph
f16vec4 downsample_4_frag_lph(vec2 coordinate)
{
    const f16vec4 tap0 = f16vec4(textureLod(sampler2D(texture0, sampler0), u.offset[0] + coordinate, 0.0));
    f16vec4 sum = fma(tap0, f16vec4(u.weight[0].x), f16vec4(0.0hf));
    const f16vec4 tap1 = f16vec4(textureLod(sampler2D(texture0, sampler0), u.offset[1] + coordinate, 0.0));
    sum = fma(tap1, f16vec4(u.weight[0].y), sum);
    const f16vec4 tap2 = f16vec4(textureLod(sampler2D(texture0, sampler0), u.offset[2] + coordinate, 0.0));
    sum = fma(tap2, f16vec4(u.weight[0].z), sum);
    const f16vec4 tap3 = f16vec4(textureLod(sampler2D(texture0, sampler0), u.offset[3] + coordinate, 0.0));
    sum = fma(tap3, f16vec4(u.weight[0].w), sum);
    return f16vec4(f16vec3(edr_scale) * sum.xyz, sum.w);
}

#endif
