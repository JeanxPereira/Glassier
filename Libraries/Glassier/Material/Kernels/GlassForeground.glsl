// The `glass_foreground_lph` kernel: the SDF sample is read from `sdf_texture` at `texcoord1` (clamp_to_edge, linear min/mag,
// nearest mip filter, implicit LOD), the source at `texcoord0`. The kernel computes in half (GlassHalf.glsl).
//
//   binding 67 source_texture   binding 68 sdf_texture   binding 33 u (GlassForegroundUniforms, 80 bytes)
//   binding 38 edr_scale
//
// The kernel's body; GlassForeground.frag is its Vulkan entry. The includer opens the file with #version 450 and the extension lines
// of GlassForeground.frag.

#ifndef GLASS_FOREGROUND_GLSL
#define GLASS_FOREGROUND_GLSL

#define GLASS_BASE 0
// fragment buffer(1): binding 32 + 1
layout(std430, binding = 33) readonly buffer GlassForegroundUniformsBlock
{
#include "GlassForegroundUniforms.glsl"
} u;

// fragment texture(4): binding 64 + 4
layout(binding = 68) uniform sampler2D sdf_texture;

#include "GlassForegroundBase.glsl"

//@re D QuartzCore glass_foreground_lph
f16vec4 glass_foreground_lph(vec2 texcoord0, vec2 texcoord1)
{
    f16vec4 sdf = sample_half4(sdf_texture, texcoord1);
    return glass_foreground_base(texcoord0, sdf);
}

#endif
