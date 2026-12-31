// The `glass_background_*_lph` kernels: the SDF comes from a texture (`sdf_texture`, sampled at `texcoord1`), the backdrop from
// `source_texture` at `texcoord0`. One program stands for all eight entries: the template bits C, R and E of
// `glass_background_base<C, R, E>` are specialization constants 0, 1 and 2 (GlassBackgroundBase.glsl); the entry
// `glass_background_all_lph` is C = R = E = true, `glass_background_minimal_lph` all false. The kernels compute in half
// (GlassHalf.glsl).
//
// Samplers: Apple's `__air_sampler_state` is clamp_to_edge with linear min/mag filters. The source texture's mip filter is
// linear, the SDF texture's nearest (and read at the implicit LOD).
//
//   binding 67 source_texture   binding 68 sdf_texture   binding 33 u (GlassBackgroundUniforms, 240 bytes)
//   binding 41 u_ext            binding 38 edr_scale
//
// The kernel's body; GlassBackground.frag is its Vulkan entry. The includer opens the file with #version 450 and the extension lines
// of GlassBackground.frag.

#ifndef GLASS_BACKGROUND_GLSL
#define GLASS_BACKGROUND_GLSL

#define GLASS_BASE 0
// fragment buffer(1): binding 32 + 1
layout(std430, binding = 33) readonly buffer GlassBackgroundUniformsBlock
{
#include "GlassBackgroundUniforms.glsl"
} u;

// fragment texture(4): binding 64 + 4
layout(binding = 68) uniform sampler2D sdf_texture;

#include "GlassBackgroundBase.glsl"

//@re D QuartzCore _Z25glass_background_base_texILb1ELb1ELb1EEDv4_DhDv2_fS1_N5metal9texture2dIDhLNS2_6accessE0ELNS2_16memory_coherenceE0EvEES6_RU11MTLconstantK23GlassBackgroundUniformsRU11MTLconstantK26GlassBackgroundUniformsExtRU11MTLconstantKDh
f16vec4 glass_background_base_tex(vec2 texcoord0, vec2 texcoord1)
{
    f16vec4 sdf = sample_half4(sdf_texture, texcoord1);
    float16_t sdf_distance = sdf.x;
    float16_t distance_width = max(fwidth_half(sdf_distance), kEpsilon);       // air.fwidth.f16
    float16_t inside = float16_t(clamp(float(-sdf_distance / distance_width) + 0.5, 0.0, 1.0));
    float16_t coverage = sdf.w * inside;

    f16vec2 shadow_sdf = f16vec2(0.0hf);
    if (coverage < 1.0hf)
    {
        f16vec4 s = sample_half4(sdf_texture, u.shadow_offset + texcoord1);
        shadow_sdf = f16vec2(s.x, s.w);
    }

    f16vec2 ring_sdf = f16vec2(0.0hf);
    if (u.ring_shadow_opacity > 0.0hf)
    {
        if (coverage > 0.0hf || u.ring_shadow_mask < 1.0hf)
        {
            f16vec4 s = sample_half4(sdf_texture, vec2(u.ring_shadow_offset) + texcoord1);
            ring_sdf = f16vec2(s.x, s.w);
        }
    }

    return glass_background_base(texcoord0, shadow_sdf, ring_sdf, sdf_distance, distance_width, vec2(sdf.yz), coverage, sdf.w);
}

//@re D QuartzCore glass_background_all_lph
f16vec4 glass_background_lph(vec2 texcoord0, vec2 texcoord1)
{
    return glass_background_base_tex(texcoord0, texcoord1);
}

#endif
