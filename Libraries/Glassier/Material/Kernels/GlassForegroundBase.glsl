// `glass_foreground_base` (the `half` instance) of QuartzCore's default.metallib, transcribed from the metallib's LLVM IR
// (glass_foreground_lph): the foreground glass of the `glass_foreground_lph` and
// `glass_foreground_sdf_lph` kernels. The kernels differ only in where the SDF sample comes from (a texture, an analytic
// evaluation), which their .frag files do. The coordinates and the SDF distance are float, the falloffs, the colour and the
// result are half (GlassHalf.glsl).
//
// What the includer provides before this file: the buffer block instance `u` with the members of GlassForegroundUniforms.glsl
// at Apple's offsets (all float: the `lph` foreground struct is the `lpf` one). `source_texture` and `edr_scale` are declared
// here. The source texture is read at the implicit LOD, so its sampler is Apple's: clamp_to_edge, linear min/mag, mip filter
// linear.

#ifndef GLASS_FOREGROUND_BASE_GLSL
#define GLASS_FOREGROUND_BASE_GLSL

#include "GlassHalf.glsl"

// fragment texture(3): binding 64 + 3
layout(binding = 67) uniform sampler2D source_texture;

#include "GlassAberrate.glsl"

// Argument `edr_scale`: a `half` (two bytes the context writes with encode_edr_resolve).
// fragment buffer(6): binding 32 + 6
layout(std430, binding = 38) readonly buffer EdrScaleBlock
{
    float16_t edr_scale;
};

// The quarter-circle falloff the IR inlines for the refraction and the aberration: the distance and the two floats narrowed
// to half, 1 - sqrt((2 - s) s) with s = saturate(inv_height * distance), times the amount, all in half.
//@re D QuartzCore _Z21glass_foreground_baseDv2_fDv4_DhN5metal9texture2dIDhLNS1_6accessE0ELNS1_16memory_coherenceE0EvEERU11MTLconstantK23GlassForegroundUniformsRU11MTLconstantKDh
float16_t falloff_half(float distance_, float inv_height, float amount)
{
    float16_t s = saturate_half(float16_t(distance_) * float16_t(inv_height));
    float16_t circle = saturate_half(sqrt((2.0hf - s) * s));
    float16_t half_amount = float16_t(amount);
    return half_amount - circle * half_amount;
}

// The IR's parameters carry no names: `uv` is the source coordinate, `sdf` the SDF sample (distance, gradient.xy, alpha).
//@re D QuartzCore _Z21glass_foreground_baseDv2_fDv4_DhN5metal9texture2dIDhLNS1_6accessE0ELNS1_16memory_coherenceE0EvEERU11MTLconstantK23GlassForegroundUniformsRU11MTLconstantKDh
f16vec4 glass_foreground_base(vec2 uv, f16vec4 sdf)
{
    float sdf_distance = float(sdf.x);
    float distance_fwidth = fwidthFine(sdf_distance);                      // air.fwidth.f32
    float sdf_alpha = float(sdf.w);
    if (sdf_alpha < 0.00100000005)                                         // 0x3F50624DE0000000
    {
        return f16vec4(0.0hf);
    }
    float distance_width = max(distance_fwidth, 9.99999975e-05);           // 0x3F1A36E2E0000000
    float coverage = clamp(0.5 - sdf_distance / distance_width, 0.0, 1.0) * sdf_alpha;
    float neg_distance = -sdf_distance;
    vec2 gradient = vec2(sdf.yz);

    // The displacement matrix turned by a direction: row 0 and row 1 of the rotated matrix.
    vec4 dm = u.displacement_mat;
    vec2 refraction_dir = u.refraction_dir;
    vec2 r0 = vec2(dot(dm.xy, refraction_dir), refraction_dir.x * dm.y - refraction_dir.y * dm.x);
    vec2 r1 = vec2(dot(dm.zw, refraction_dir), refraction_dir.x * dm.w - refraction_dir.y * dm.z);
    vec2 refraction_direction = vec2(dot(r0, gradient), dot(r1, gradient));
    float refraction_k = float(falloff_half(neg_distance - u.refraction_offset, u.inv_refraction_height, u.refraction_amount));
    vec2 refraction = vec2(refraction_k) * refraction_direction;

    vec2 aberration_dir = u.aberration_dir;
    vec2 a0 = vec2(dot(dm.xy, aberration_dir), aberration_dir.x * dm.y - aberration_dir.y * dm.x);
    vec2 a1 = vec2(dot(dm.zw, aberration_dir), aberration_dir.x * dm.w - aberration_dir.y * dm.z);
    vec2 aberration_direction = vec2(dot(a1, gradient), dot(a0, gradient));
    float aberration_k = float(falloff_half(neg_distance - u.aberration_offset, u.inv_aberration_height, u.aberration_amount));
    vec2 aberration = vec2(aberration_k) * aberration_direction;

    vec2 center = refraction + uv;
    f16vec4 backdrop = aberrate_texture(center, aberration, false, false, 0.0hf, f16vec2(0.0hf));

    float16_t alpha = float16_t(coverage * float(backdrop.w));
    float16_t scaled_alpha = edr_scale * alpha;
    f16vec4 color = f16vec4(f16vec3(scaled_alpha) * backdrop.xyz, alpha);

    float edge_span = u.edge_end - u.edge_start;
    float edge_inv = 1.0 / edge_span;
    float edge_offset = -u.edge_start / edge_span;
    // An edge of no width (Siri's orb: start and end 0) gives a NaN, which Metal's clamp takes to its lower bound and GLSL's leaves open.
    float edge_x = fma(sdf_distance, edge_inv, edge_offset);
    float edge_t = isnan(edge_x) ? 0.0 : clamp(edge_x, 0.0, 1.0);
    float edge_opacity = mix_air(u.edge_opacity_start, u.edge_opacity_end, edge_t);
    return f16vec4(float16_t(1.0 - edge_opacity)) * color;
}

#endif
