// Texture function 62 of the uber fragment function (fixed_frag_lph_cph, QuartzCore.default_mod237 on 26B131): the gradient
// along a shape of a CASDFGradientContourEffect, as CA::OGL::SDFNode::apply's effect 4 draws it (the Siri glass's contour
// gradient). The switch calls `UberShader<half,half>::sdf_gradient_contour(image0, a0..3, a4..7, a8..11, start, end,
// texcoord1A)` (IR 4342..4357): the union at 208 as five half4s (texture_function_info 0x9c 0x8c 0x8c: twelve halves from
// Context+176, the start colour from Context+256 and the end from Context+336), and the second coordinate, the effect layer's
// rect mapped by GradientContourRectState::map_ (u, v in 0..1).
//
// a0 the effect offset, a1 -1 / radius, a2 and a3 the shadow gradient's start and end, a4 the shadow effect offset, a5 the
// shadow alpha, a7 the gradient offset, a8 and a9 the angle's sine and cosine. Colours premultiplied.

#ifndef UBER_SDF_CONTOUR_GLSL
#define UBER_SDF_CONTOUR_GLSL

#include "UberSdfEffect.glsl"

// IR 7533..7610: the position along the angle in half; the gradient's mix and the shadow's (start and end reversed), the
// shadow's falloff a polynomial of the distance; the shadow over the gradient; the shape's coverage past the effect offset.
//@re D QuartzCore _ZN10UberShaderIDhDhE20sdf_gradient_contourEDv4_DhS1_S1_S1_S1_S1_Dv2_f
f16vec4 sdf_gradient_contour(f16vec4 field, f16vec4 a, f16vec4 b, f16vec4 c, f16vec4 start, f16vec4 end, vec2 uv)
{
    float16_t t = float16_t((uv.x - 0.5) * float(c.x) + (uv.y - 0.5) * float(c.y));                  // %8..%19
    float16_t p = float16_t((float(t * 2.0hf) + 1.0) * 0.5);                                         // %20..%24
    float16_t m = clamp((p - b.w) / (1.0hf - b.w), 0.0hf, 1.0hf);                                    // %25..%29
    float16_t s = clamp((p - a.z) / (a.w - a.z), 0.0hf, 1.0hf);                                      // %30..%35
    f16vec4 main = mix(start, end, f16vec4(m));                                                      // %38
    f16vec4 shadow = mix(end, start, f16vec4(s));                                                    // %41
    float16_t x = clamp(a.y * 0.25hf * (b.x + field.x) + 0.5hf, 0.0hf, 1.0hf) * 4.0hf - 2.0hf;      // %42..%51
    float16_t x2 = x * x;                                                                            // %52
    float16_t poly = fma(fma(fma(fma(0.0029544830322265625hf, x2, -0.034454345703125hf), x2, 1.68213e-1hf), x2, -0.560546875hf), x, 0.5hf); // %53..%56
    f16vec4 over = f16vec4(b.y * field.w * poly) * shadow;                                           // %57..%63
    f16vec4 colour = f16vec4(1.0hf - over.w) * main + over;                                          // %64..%69
    float16_t e = a.x + field.x;                                                                     // %70, %71
    float d = float(-e);                                                                             // %72, %73
    float width = clamp(max(fwidthFine(d), kSdfEdgeWidthFloor), 0.0, 1.0);                           // %74..%76
    float16_t coverage = float16_t(clamp(d / width + 0.5, 0.0, 1.0) * float(field.w));               // %77..%82
    coverage = e > 1.0hf ? 0.0hf : coverage;                                                         // %83, %84
    return colour * f16vec4(coverage);                                                               // %87
}

// Image 0 and texture function 62.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_sdf_contour(vec2 texcoord0A, vec2 texcoord1A)
{
    return sdf_gradient_contour(uber_image0(texcoord0A), uber_uniforms.function_args[0], uber_uniforms.function_args[1],
                                uber_uniforms.function_args[2], uber_uniforms.function_args[3], uber_uniforms.function_args[4],
                                texcoord1A);
}

#endif
