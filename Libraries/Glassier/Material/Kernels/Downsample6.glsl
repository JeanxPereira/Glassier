// QuartzCore's downsample_6_frag_lph (default.metallib on 26B131, QuartzCore.default_mod162), texture function 28: three pairs of
// samples of `texture0` at `texcoord0` less and plus `u.offset[0..2]`, each pair under its weight; the colour (not the alpha) is then
// scaled by `edr_scale`. The bindings are Downsample4.glsl's.

#ifndef DOWNSAMPLE_6_GLSL
#define DOWNSAMPLE_6_GLSL

spirv_execution_mode(capabilities = [4467], 4462, 16);

layout(binding = 67) uniform texture2D texture0;
layout(binding = 192) uniform sampler sampler0;

layout(std430, binding = 33) readonly buffer DownsampleBlurUniforms
{
    layout(offset = 0) vec2 offset[8];
    layout(offset = 64) f16vec4 weight[2];
} u;

layout(std430, binding = 38) readonly buffer EdrScale
{
    float16_t edr_scale;
};

//@re D QuartzCore downsample_6_frag_lph
f16vec4 downsample_6_frag_lph(vec2 coordinate)
{
    f16vec4 sum = f16vec4(0.0hf);
    for (int i = 0; i < 3; ++i)
    {
        const f16vec4 before = f16vec4(textureLod(sampler2D(texture0, sampler0), coordinate - u.offset[i], 0.0));
        const f16vec4 after = f16vec4(textureLod(sampler2D(texture0, sampler0), coordinate + u.offset[i], 0.0));
        sum += u.weight[0][i] * (after + before);
    }
    return f16vec4(f16vec3(edr_scale) * sum.xyz, sum.w);
}

#endif
