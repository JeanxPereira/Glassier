// QuartzCore's downsample_8_frag_lph (default.metallib on 26B131, QuartzCore.default_mod161), texture function 29: sixteen samples
// of `texture0` at level 0, the offsets u.offset[0..3] under the signs (+, +), (+, -), (-, +), (-, -), each weighted 1 / 16 and summed
// by fused multiply-adds in that order from zero; the colour (not the alpha) is then scaled by `edr_scale`. The bindings are
// Downsample4.glsl's; `weight` is in the block and not read.

#ifndef DOWNSAMPLE_8_GLSL
#define DOWNSAMPLE_8_GLSL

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

//@re D QuartzCore downsample_8_frag_lph
f16vec4 downsample_8_frag_lph(vec2 coordinate)
{
    const vec2 signs[4] = vec2[4](vec2(1.0, 1.0), vec2(1.0, -1.0), vec2(-1.0, 1.0), vec2(-1.0, -1.0));
    f16vec4 sum = f16vec4(0.0hf);
    for (int s = 0; s < 4; ++s)
        for (int k = 0; k < 4; ++k) {
            const f16vec4 tap = f16vec4(textureLod(sampler2D(texture0, sampler0), u.offset[k] * signs[s] + coordinate, 0.0));
            sum = fma(tap, f16vec4(0.0625hf), sum);
        }
    return f16vec4(f16vec3(edr_scale) * sum.xyz, sum.w);
}

#endif
