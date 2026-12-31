// An SDF element of a group drawn into the group's field (LayerNode::apply's element branch, 0x18dd8ab94 on 26B131):
// fixed_frag_lph_cph for texture function 1 (texture_function_info[1] has no flags; the uber function returns image 0)
// over the analytic field of image function 20, 21 or 22 (specialization constant 47), through blend function 58
// (`sdf_union`) or 59 (`sdf_subtraction`), which read the field drawn so far (the destination), or 63 (none: the first
// element, and an element whose bounds miss the union, which the pipeline's blend 1 or 3 then writes). The smoothness is
// the Uniform's half at 96 (encode_uniform_blend_arg's draw state +288, LayerNode::apply's max(smoothness, 0.0001)).
//
// The includer opens the file with `#version 450` and the extensions GlassHalf.glsl names, and defines
// UBER_SDF_EFFECT_ANALYTIC.

#ifndef UBER_SDF_ELEMENT_GLSL
#define UBER_SDF_ELEMENT_GLSL

#include "UberSdfEffect.glsl"

// The smooth union of the element `src` with the field `dest` (QuartzCore.default_mod237): a destination of alpha 0 is
// the distance 1e4 with no gradient; the blend width h is k narrowed by how far the two gradients face apart; the
// distance is mixed in float, the gradient in half; the alpha 1.
//@re D QuartzCore _ZN2CA3OGL5Metal12ShaderUtils_IDhE9sdf_unionEDv4_DhS4_Dh
f16vec4 sdf_union(f16vec4 src, f16vec4 dest, float16_t k)
{
    f16vec4 d = dest.w == 0.0hf ? f16vec4(10000.0hf, 0.0hf, 0.0hf, 0.0hf) : dest;            // %4..%6
    f16vec2 sg = src.yz, dg = d.yz;                                                         // %9, %10
    float16_t h = saturate_half(0.5hf - dot(sg, dg) * 0.5hf) * k;                          // %11..%15
    float16_t t = saturate_half((d.x - src.x) * 0.5hf / h + 0.5hf);                        // %16..%20
    float x = mix_air(float(d.x), float(src.x), float(t));                                 // %21..%24
    float16_t bend = h * t * (1.0hf - t);                                                  // %25..%27
    float16_t distance_ = float16_t(x - float(bend));                                      // %28..%30
    f16vec2 g = mix_air(dg, sg, f16vec2(t));                                               // %31..%33
    return f16vec4(distance_, g, 1.0hf);
}

// The smooth subtraction of the element `src` from the field `dest`: as sdf_union with the element's distance and gradient
// negated (the gradients' agreement widens h, the sum of the distances sets t).
//@re D QuartzCore _ZN2CA3OGL5Metal12ShaderUtils_IDhE15sdf_subtractionEDv4_DhS4_Dh
f16vec4 sdf_subtraction(f16vec4 src, f16vec4 dest, float16_t k)
{
    f16vec4 d = dest.w == 0.0hf ? f16vec4(10000.0hf, 0.0hf, 0.0hf, 0.0hf) : dest;            // %4..%6
    f16vec2 sg = src.yz, dg = d.yz;                                                         // %9, %10
    float16_t h = (dot(sg, dg) * 0.5hf + 0.5hf) * k;                                       // %11..%14
    float16_t t = saturate_half((d.x + src.x) * 0.5hf / h + 0.5hf);                        // %15..%19
    float x = mix_air(float(-src.x), float(d.x), float(t));                                // %20..%24
    float16_t bend = (1.0hf - t) * t * h;                                                  // %25..%27
    float16_t distance_ = float16_t(x + float(bend));                                      // %28..%30
    f16vec2 g = mix_air(-sg, dg, f16vec2(t));                                              // %31..%34
    return f16vec4(distance_, g, 1.0hf);
}

// Texture function 1 through the blend function (`switch i8`, `i8 58`, `i8 59`): the smoothness is the first half of
// the Uniform's second member (GEP `i32 1, i64 0`, element 0); 63 returns image 0.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_sdf_element(vec2 texcoord0A, f16vec4 dest)
{
    f16vec4 c = uber_image0(texcoord0A);
    if (fc_blend_function == 58u) return sdf_union(c, dest, uber_uniforms.blend_args[0].x);
    if (fc_blend_function == 59u) return sdf_subtraction(c, dest, uber_uniforms.blend_args[0].x);
    return c;
}

#endif
