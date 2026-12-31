// The colour matrix of the uber fragment function (fixed_frag_lph_cph, QuartzCore.default_mod237 on 26B131) as pure functions:
// vibrant_color_matrix (texture function 53 and blend 43's steps) and the backdrop-aware blend 42 built on it. Kept apart from
// UberSdfEffect.glsl and UberFixed.glsl, whose uniform blocks and function constants differ, so both include the same text.
//
// The includer opens the file with `#version 450` and the extensions GlassHalf.glsl names.

#ifndef UBER_VIBRANT_MATRIX_GLSL
#define UBER_VIBRANT_MATRIX_GLSL

#include "GlassHalf.glsl"

// %6..%42: the destination unpremultiplied (by its alpha, at least the epsilon), through the matrix's columns summed in
// the IR's order, the alpha saturated and multiplied back in, all of it scaled by image 0's alpha; then, with a clamp
// above 0, either the hue-preserving scale of the unpremultiplied colour down to the clamp (%46..%74) or each channel
// clamped to -0.75 .. clamp (%75..%88), multiplied by the alpha again.
//@re D QuartzCore _ZN10UberShaderIDhDhE20vibrant_color_matrixEDv4_DhS1_PU11MTLconstantKS1_DhDh
f16vec4 vibrant_color_matrix(f16vec4 image, f16vec4 dest, f16vec4 m0, f16vec4 m1, f16vec4 m2, f16vec4 m3, f16vec4 m4,
                             float16_t clamp_, float16_t preserve_hue)
{
    f16vec3 c = dest.rgb / f16vec3(max(dest.a, kEpsilon));                   // %6..%11
    f16vec4 r = (((f16vec4(c.r) * m0 + f16vec4(c.g) * m1) + f16vec4(c.b) * m2) + m3 * f16vec4(dest.a)) + m4; // %12..%32
    float16_t a = saturate_half(r.a);                                        // %34
    f16vec4 o = f16vec4(r.rgb * f16vec3(a), a) * f16vec4(image.a);           // %35..%42
    if (clamp_ > 0.0hf) {                                                    // %43
        f16vec3 u = o.rgb / f16vec3(max(o.a, kEpsilon));                     // %47..%52, %76..%81
        if (preserve_hue > 0.0hf) {                                          // %45
            float16_t top = max(max(u.r, u.g), u.b);                         // %57, %59
            if (top > clamp_)                                                // %60
                u = f16vec3(clamp_ / top) * u;                               // %62..%65
        } else {
            u = clamp(u, f16vec3(-0.75hf), f16vec3(clamp_));                 // %84
        }
        o = f16vec4(u * f16vec3(o.a), o.a);                                  // %72, %86
    }
    return o;
}

// %7..%97 of the blend: vibrant_color_matrix's steps with the backdrop in the destination's place (unpremultiplied, through
// the columns, the alpha saturated, scaled by the source's alpha, clamped), then the destination under it.
//@re D QuartzCore _ZN10UberShaderIDhDhE41backdrop_aware_vibrant_color_matrix_soverEDv4_DhS1_S1_PU11MTLconstantKS1_DhDh
f16vec4 backdrop_aware_vibrant_color_matrix_sover(f16vec4 src, f16vec4 backdrop, f16vec4 dest, f16vec4 m0, f16vec4 m1,
                                                  f16vec4 m2, f16vec4 m3, f16vec4 m4, float16_t clamp_,
                                                  float16_t preserve_hue)
{
    f16vec4 o = vibrant_color_matrix(src, backdrop, m0, m1, m2, m3, m4, clamp_, preserve_hue);
    return f16vec4(1.0hf - o.a) * dest + o;
}

#endif
