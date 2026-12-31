// QuartzCore's upsample_frag_lph (default.metallib on 26B131, QuartzCore.default_mod158), texture function 30: four texels along
// `direction` ((1, 0) or (0, 1)) under the weights of a quintic of the distance; the colour (not the alpha) is then scaled by
// `edr_scale`. upsample_vert_lph (mod143) gives it the coordinate in texels less half the direction; here the vertex stage is
// DownsampleBlur.vert's, and the fragment makes that from its coordinate. The other bindings are Downsample4.glsl's.

#ifndef UPSAMPLE_GLSL
#define UPSAMPLE_GLSL

spirv_execution_mode(capabilities = [4467], 4462, 16);

layout(binding = 67) uniform texture2D texture0;
layout(binding = 192) uniform sampler sampler0;

layout(std430, binding = 33) readonly buffer UpsampleDirection
{
    vec2 direction;
} u;

layout(std430, binding = 38) readonly buffer EdrScale
{
    float16_t edr_scale;
};

//@re D QuartzCore upsample_frag_lph
f16vec4 upsample_frag_lph(vec2 coordinate)
{
    const vec2 texel = 1.0 / vec2(textureSize(sampler2D(texture0, sampler0), 0));
    const vec2 at = coordinate / texel - 0.5 * u.direction;
    const vec2 whole = floor(at);
    const vec2 base = mix(at, whole, u.direction) * texel;
    const float back = dot(whole - at, u.direction);
    const vec4 x = vec4(back + 1.0, -back, back + 1.0, -back);
    const vec4 a = vec4(-0.29216513, -0.410868406, -0.410868406, -0.29216513), b = vec4(1.02524567, 0.782865942, 0.782865942, 1.02524567);
    const vec4 c = vec4(-0.524229109, 1.04059362, 1.04059362, -0.524229109), d = vec4(-0.208851397, -2.41189218, -2.41189218, -0.208851397);
    const f16vec4 weight = f16vec4(x * x * (((a * x + b) * x + c) * x + d) + vec4(0.0, 1.0, 1.0, 0.0));
    const vec2 half_step = texel * u.direction * 0.5;
    f16vec4 sum = f16vec4(textureLod(sampler2D(texture0, sampler0), base - half_step, 0.0)) * weight.x;
    sum += f16vec4(textureLod(sampler2D(texture0, sampler0), base + half_step, 0.0)) * weight.y;
    sum += f16vec4(textureLod(sampler2D(texture0, sampler0), base + 3.0 * half_step, 0.0)) * weight.z;
    sum += f16vec4(textureLod(sampler2D(texture0, sampler0), base + 5.0 * half_step, 0.0)) * weight.w;
    return f16vec4(f16vec3(edr_scale) * sum.xyz, sum.w);
}

#endif
