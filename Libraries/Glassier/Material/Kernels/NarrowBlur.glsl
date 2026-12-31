// QuartzCore's narrow_blur_{7,11,15,19,23,27}_frag_lph (default.metallib on 26B131, QuartzCore.default_mod168..173): one
// axis of a separable Gaussian in bilinear pairs. Pair i is two samples of `texture0` at `texcoord0 - u.offset[i]` and
// `texcoord0 + u.offset[i]`, at the implicit level of detail, summed and scaled by the pair's weight (`u.weight`, eight
// halves: weight[0].xyzw then weight[1].xyzw); a kernel of width N reads (N - 3) / 4 pairs (7: 2, 11: 3, ..., 27: 7). The
// pairs' products are added in the order each kernel's IR adds them (fast-math reassociated, so it differs by width). With
// `u.divide` not zero the sum is divided by max(1.0004e-3, its alpha); the colour (not the alpha) is then scaled by
// `edr_scale`. The arithmetic is in half where the IR's is; a sample of a texture2d<half> is the sampler's result narrowed
// to half.
//
// Bindings: a Metal index i is binding 32 + i for a buffer, 64 + i for a texture and 192 + i for a sampler: texture0 is
// texture(3) (67), sampler0 sampler(0) (192), u (NarrowBlurUniforms, 88 bytes) buffer(1) (33), edr_scale (a half) buffer(6) (38).
// NarrowBlur.frag is the Vulkan entry; the includer opens the file with #version 450 and its extension lines.

#ifndef NARROW_BLUR_GLSL
#define NARROW_BLUR_GLSL

// Metal's half rounds to nearest even in every operation; Vulkan leaves 16-bit rounding to the implementation unless the shader
// asks for RoundingModeRTE (execution mode 4462, width 16, capability 4467).
spirv_execution_mode(capabilities = [4467], 4462, 16);

layout(binding = 67) uniform texture2D texture0;
layout(binding = 192) uniform sampler sampler0;

// NarrowBlurUniforms, as the kernels' air.struct_type_info lays it out: float2 offset[8] at 0, half4 weight[2] at 64, half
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

//@own: one pair of the narrow kernels, the two samples summed (the IR adds the + offset's sample to the - offset's) and scaled by the pair's weight
f16vec4 narrow_blur_pair(vec2 coordinate, int pair)
{
    const f16vec4 minus = f16vec4(texture(sampler2D(texture0, sampler0), coordinate - u.offset[pair]));
    const f16vec4 plus = f16vec4(texture(sampler2D(texture0, sampler0), u.offset[pair] + coordinate));
    const float16_t w = pair < 4 ? u.weight[0][pair] : u.weight[1][pair - 4];
    return (plus + minus) * f16vec4(w);
}

//@own: the end every narrow kernel shares: the divide by the alpha when u.divide is set, then the colour scaled by edr_scale
f16vec4 narrow_blur_finish(f16vec4 sum)
{
    if (u.divide != 0.0hf)
        sum = sum / f16vec4(max(0.0010004043579101562hf, sum.w));
    return f16vec4(f16vec3(edr_scale) * sum.xyz, sum.w);
}

//@re D QuartzCore narrow_blur_7_frag_lph
f16vec4 narrow_blur_7_frag_lph(vec2 coordinate)
{
    return narrow_blur_finish(narrow_blur_pair(coordinate, 1) + narrow_blur_pair(coordinate, 0));
}

//@re D QuartzCore narrow_blur_11_frag_lph
f16vec4 narrow_blur_11_frag_lph(vec2 coordinate)
{
    const f16vec4 p0 = narrow_blur_pair(coordinate, 0);
    const f16vec4 p1 = narrow_blur_pair(coordinate, 1);
    const f16vec4 p2 = narrow_blur_pair(coordinate, 2);
    return narrow_blur_finish((p2 + p0) + p1);
}

//@re D QuartzCore narrow_blur_15_frag_lph
f16vec4 narrow_blur_15_frag_lph(vec2 coordinate)
{
    const f16vec4 p0 = narrow_blur_pair(coordinate, 0);
    const f16vec4 p1 = narrow_blur_pair(coordinate, 1);
    const f16vec4 p2 = narrow_blur_pair(coordinate, 2);
    const f16vec4 p3 = narrow_blur_pair(coordinate, 3);
    return narrow_blur_finish(((p3 + p0) + p2) + p1);
}

//@re D QuartzCore narrow_blur_19_frag_lph
f16vec4 narrow_blur_19_frag_lph(vec2 coordinate)
{
    const f16vec4 p0 = narrow_blur_pair(coordinate, 0);
    const f16vec4 p1 = narrow_blur_pair(coordinate, 1);
    const f16vec4 p2 = narrow_blur_pair(coordinate, 2);
    const f16vec4 p3 = narrow_blur_pair(coordinate, 3);
    const f16vec4 p4 = narrow_blur_pair(coordinate, 4);
    return narrow_blur_finish((((p3 + p0) + p2) + p1) + p4);
}

//@re D QuartzCore narrow_blur_23_frag_lph
f16vec4 narrow_blur_23_frag_lph(vec2 coordinate)
{
    const f16vec4 p0 = narrow_blur_pair(coordinate, 0);
    const f16vec4 p1 = narrow_blur_pair(coordinate, 1);
    const f16vec4 p2 = narrow_blur_pair(coordinate, 2);
    const f16vec4 p3 = narrow_blur_pair(coordinate, 3);
    const f16vec4 p4 = narrow_blur_pair(coordinate, 4);
    const f16vec4 p5 = narrow_blur_pair(coordinate, 5);
    return narrow_blur_finish(((((p3 + p0) + p2) + p1) + p5) + p4);
}

//@re D QuartzCore narrow_blur_27_frag_lph
f16vec4 narrow_blur_27_frag_lph(vec2 coordinate)
{
    const f16vec4 p0 = narrow_blur_pair(coordinate, 0);
    const f16vec4 p1 = narrow_blur_pair(coordinate, 1);
    const f16vec4 p2 = narrow_blur_pair(coordinate, 2);
    const f16vec4 p3 = narrow_blur_pair(coordinate, 3);
    const f16vec4 p4 = narrow_blur_pair(coordinate, 4);
    const f16vec4 p5 = narrow_blur_pair(coordinate, 5);
    const f16vec4 p6 = narrow_blur_pair(coordinate, 6);
    return narrow_blur_finish((((((p3 + p0) + p2) + p1) + p6) + p5) + p4);
}

//@own: the kernel of a width, as the narrow kernels' texture functions 33..38 name them (BlurState::narrow_blur)
f16vec4 narrow_blur_frag_lph(int width, vec2 coordinate)
{
    if (width == 7) return narrow_blur_7_frag_lph(coordinate);
    if (width == 11) return narrow_blur_11_frag_lph(coordinate);
    if (width == 15) return narrow_blur_15_frag_lph(coordinate);
    if (width == 19) return narrow_blur_19_frag_lph(coordinate);
    if (width == 23) return narrow_blur_23_frag_lph(coordinate);
    return narrow_blur_27_frag_lph(coordinate);
}

#endif
