// Texture function 60 of the uber fragment function (fixed_frag_lph_cph, QuartzCore.default_mod237 on 26B131): the fill of a
// CASDFFillEffect as CA::OGL::SDFNode::apply's effect 2 draws it (the tint group's destIn mask). The texture function switch
// calls `ShaderUtils_<half>::sdf_fill(image0, args[0], args[1])` (IR line 4232): the field of image 0 (UberSdfEffect.glsl's
// uber_image0: a sampled field surface or the analytic field of image function 20, 21 or 22) as a coverage of the distance
// past the effect offset, times the field's alpha, times the colour; nothing where the distance is above 1.
//
// The Uniform's union at 208 is two half4s (texture_function_info[60], 0x18e105dc4, `00 8c 8c`): Context+176 (the effect
// offset, then zeros) at 208 and Context+256 (the colour) at 216, the GEPs `i32 9` and `i32 9, i32 0, i32 0, i64 2`.
// tex_image_count[60] (0x18e11060c) is 1. texture_function_info[60]'s flags are 0, so a destIn blend (8) is the pipeline's
// (lift_blend_function) and the fragment's blend is 63.
//
// The includer opens the file with `#version 450` and the extensions GlassHalf.glsl names.

#ifndef UBER_SDF_FILL_GLSL
#define UBER_SDF_FILL_GLSL

#include "UberSdfEffect.glsl"

// %4..%22: e = args.x + field.x (half), d = -e widened; the coverage saturate(d / saturate(max(fwidth(d), 1e-4)) + 0.5)
// narrowed to half times field.w, 0 where e > 1; times the colour.
//@re D QuartzCore _ZN2CA3OGL5Metal12ShaderUtils_IDhE8sdf_fillEDv4_DhS4_S4_
f16vec4 sdf_fill(f16vec4 field, f16vec4 args, f16vec4 color)
{
    float16_t e = args.x + field.x;                                           // %4..%6
    float d = float(-e);                                                      // %7, %8
    float width = clamp(max(fwidthFine(d), kSdfEdgeWidthFloor), 0.0, 1.0);    // %9..%11
    float16_t coverage = float16_t(clamp(d / width + 0.5, 0.0, 1.0));         // %12..%15
    float16_t a = field.w * coverage;                                         // %16, %17
    a = e > 1.0hf ? 0.0hf : a;                                                // %18, %19
    return f16vec4(a) * color;                                                // %20..%22
}

// Image 0 and texture function 60.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_sdf_fill(vec2 texcoord0A)
{
    return sdf_fill(uber_image0(texcoord0A), uber_uniforms.function_args[0], uber_uniforms.function_args[1]);
}

#endif
