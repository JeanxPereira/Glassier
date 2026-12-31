// The `glass_background_sdf_*_lph` kernels: the SDF is analytic (GlassSdf.glsl) from the `SdfFragmentUniforms` in front of the
// glass uniforms, evaluated at `sdf_uv`; the backdrop is `source_texture` at `src_uv`. As in GlassBackgroundTex.frag one
// program stands for the eight entries, the template bits C, R and E being specialization constants 0, 1 and 2. The kernels
// compute in half (GlassHalf.glsl).
//
//   binding 67 source_texture   binding 33 u (GlassBackgroundUniformsSdf: the SDF's 48 bytes, then the 240 of the glass)
//   binding 41 u_ext            binding 38 edr_scale
//
// The sampler is Apple's: clamp_to_edge, linear min/mag, linear mip filter.
//
// The kernel's body; GlassBackgroundSdf.frag is its Vulkan entry. The includer opens the file with #version 450 and the extension lines
// of GlassBackgroundSdf.frag.

#ifndef GLASS_BACKGROUND_SDF_GLSL
#define GLASS_BACKGROUND_SDF_GLSL

#define GLASS_BASE 48
// fragment buffer(1): binding 32 + 1
layout(std430, binding = 33) readonly buffer GlassBackgroundUniformsSdfBlock
{
    layout(offset = 0)  vec4 arg;      // SdfFragmentUniforms: the field names are the metallib's
    layout(offset = 16) vec4 tr;
    layout(offset = 32) vec4 arg2;
#include "GlassBackgroundUniforms.glsl"
} u;

#include "GlassBackgroundBase.glsl"
#include "GlassSdf.glsl"

//@re D QuartzCore _Z25glass_background_base_inlILb1ELb1ELb1EEDv4_DhDv2_fS1_N5metal9texture2dIDhLNS2_6accessE0ELNS2_16memory_coherenceE0EvEERU11MTLconstantK23GlassBackgroundUniformsRU11MTLconstantK19SdfFragmentUniformsRU11MTLconstantK26GlassBackgroundUniformsExtRU11MTLconstantKDh
f16vec4 glass_background_base_inl(vec2 src_uv, vec2 sdf_uv)
{
    SdfFragmentUniforms sdf = SdfFragmentUniforms(u.arg, u.tr, u.arg2);
    int mode = int(sdf.arg.z);

    float16_t sdf_distance = 0.0hf;
    float16_t distance_width = kEpsilon;
    float16_t coverage = 0.0hf;
    vec2 gradient = vec2(0.0);
    if (mode > -1)
    {
        f16vec4 s = compute_sdf_with_mode(sdf_uv, mode, sdf);
        sdf_distance = s.x;
        gradient = vec2(s.yz);
        distance_width = max(fwidth_half(sdf_distance), kEpsilon);              // air.fwidth.f16
        float16_t inside = float16_t(clamp(float(-sdf_distance / distance_width) + 0.5, 0.0, 1.0));
        coverage = s.w * inside;
    }

    f16vec2 shadow_sdf = f16vec2(0.0hf);
    if (coverage < 1.0hf)
    {
        f16vec4 s = compute_sdf_with_mode(u.shadow_offset + sdf_uv, abs(mode) | 4, sdf);
        shadow_sdf = f16vec2(s.x, s.w);
    }

    f16vec2 ring_sdf = f16vec2(0.0hf);
    if (u.ring_shadow_opacity > 0.0hf)
    {
        if (coverage > 0.0hf || u.ring_shadow_mask < 1.0hf)
        {
            f16vec4 s = compute_sdf_with_mode(vec2(u.ring_shadow_offset) + sdf_uv, abs(mode) | 4, sdf);
            ring_sdf = f16vec2(s.x, s.w);
        }
    }

    float16_t sdf_alpha = mode > -1 ? 1.0hf : 0.0hf;
    return glass_background_base(src_uv, shadow_sdf, ring_sdf, sdf_distance, distance_width, gradient, coverage, sdf_alpha);
}

//@re D QuartzCore glass_background_sdf_all_lph
f16vec4 glass_background_sdf_lph(vec2 sdf_uv, vec2 src_uv)
{
    return glass_background_base_inl(src_uv, sdf_uv);
}

#endif
