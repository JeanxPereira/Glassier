// The `glass_foreground_sdf_lph` kernel: the SDF sample is analytic (GlassSdf.glsl) from the `SdfFragmentUniforms` in front of
// the foreground uniforms, evaluated at `sdf_uv`; the source is read at `src_uv`. The kernel computes in half
// (GlassHalf.glsl).
//
//   binding 67 source_texture   binding 33 u (GlassForegroundSdfUniforms, 128 bytes)   binding 38 edr_scale
//
// The kernel's body; GlassForegroundSdf.frag is its Vulkan entry. The includer opens the file with #version 450 and the extension lines
// of GlassForegroundSdf.frag.

#ifndef GLASS_FOREGROUND_SDF_GLSL
#define GLASS_FOREGROUND_SDF_GLSL

#define GLASS_BASE 48
// fragment buffer(1): binding 32 + 1
layout(std430, binding = 33) readonly buffer GlassForegroundSdfUniformsBlock
{
    layout(offset = 0)  vec4 arg;      // SdfFragmentUniforms: the field names are the metallib's
    layout(offset = 16) vec4 tr;
    layout(offset = 32) vec4 arg2;
#include "GlassForegroundUniforms.glsl"
} u;

#include "GlassForegroundBase.glsl"
#include "GlassSdf.glsl"

//@re D QuartzCore glass_foreground_sdf_lph
f16vec4 glass_foreground_sdf_lph(vec2 sdf_uv, vec2 src_uv)
{
    SdfFragmentUniforms sdf = SdfFragmentUniforms(u.arg, u.tr, u.arg2);
    int mode = int(abs(sdf.arg.z));
    f16vec4 sdf_sample = compute_sdf_with_mode(sdf_uv, mode, sdf);
    return glass_foreground_base(src_uv, sdf_sample);
}

#endif
