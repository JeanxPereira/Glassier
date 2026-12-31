// Texture function 53 of the uber fragment function (fixed_frag_lph_cph, QuartzCore.default_mod237 on 26B131): the draw
// CA::OGL::render_vibrant_color_matrix (0x18deb68cc) makes for a vibrantColorMatrix filter without inputBackdropAware.
// The texture function switch (`switch i8 %98`, `i8 53, label %2272`) calls
// `UberShader<half,half>::vibrant_color_matrix(image0, dest, &Uniform.union, clamp, preserve_hue)`: the destination colour
// (%341: the render target's colour, here through framebuffer fetch) goes through the colour matrix and image 0's alpha
// scales the result. Image 0 is the filter's source surface as bind_filter_surface (0x18e00e070) binds it: image function
// 0 (a sample of `img_tex_0A` with the lod bias) when the surface is not the current target, 42 (the destination itself:
// the image function switch's `i8 42, label %759`, which takes %341) when it is. Blend function 63 (none), no colour
// program, no premultiply, no EDR or HDR stage, as the SDF effect instance (UberSdfEffect.glsl).
//
// The Uniform's union at 208 is vcm_clamped (air.struct_type_info !65): the colour matrix as five half4 columns
// (`color_matrix4x4_bias`, 208..248), `clamp` (248, a half) and `preserve_hue` (250), loaded as the GEPs `i32 9, i32 1,
// i64 8` and `i64 10` of the union's byte array (at union +32).
//
// The specialization constants are UberSdfEffect.glsl's: 28 fc_texture_function (53 here), 47 fc_image_function0 (0 or
// 42). The includer opens the file with `#version 450` and the extensions GlassHalf.glsl names.

#ifndef UBER_VIBRANT_COLOR_MATRIX_GLSL
#define UBER_VIBRANT_COLOR_MATRIX_GLSL

#include "UberPlus.glsl"
#include "UberSdfEffect.glsl"
#include "UberVibrantMatrix.glsl"

#ifndef UBER_SDF_EFFECT_ANALYTIC
// Image 0 and texture function 53 for a draw whose destination colour is `dest`.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_vibrant_color_matrix(vec2 texcoord0A, f16vec4 dest)
{
    f16vec4 image0 = fc_image_function0 == 42u ? dest
                                                : f16vec4(texture(sampler2D(img_tex_0A, img_samp_0), texcoord0A, uber_lod_bias));
    return vibrant_color_matrix(image0, dest, uber_uniforms.function_args[0], uber_uniforms.function_args[1],
                                uber_uniforms.function_args[2], uber_uniforms.function_args[3],
                                uber_uniforms.function_args[4], uber_uniforms.function_args[5].x,
                                uber_uniforms.function_args[5].y);
}
#endif

// The blend function 43 of the uber function (`switch i8 %100`, `i8 43`): the compositing vibrant colour matrix
// prepare_compositing_filter (0x18deb7314) gives a layer whose lone vibrantColorMatrix filter prepare_layer_image reduced
// to compositing filter 780. %6..%88 are vibrant_color_matrix's with the draw's colour in image 0's place; %90..%96 add
// the destination under it, (1 - o.a) dest + o.
//@re D QuartzCore _ZN10UberShaderIDhDhE26vibrant_color_matrix_soverEDv4_DhS1_PU11MTLconstantKS1_DhDh
f16vec4 vibrant_color_matrix_sover(f16vec4 src, f16vec4 dest, f16vec4 m0, f16vec4 m1, f16vec4 m2, f16vec4 m3, f16vec4 m4,
                                   float16_t clamp_, float16_t preserve_hue)
{
    f16vec4 o = vibrant_color_matrix(src, dest, m0, m1, m2, m3, m4, clamp_, preserve_hue);
    return f16vec4(1.0hf - o.a) * dest + o;
}

// A colour through the blends that take no arguments: 26, 61, or none (63).
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_blend_plain(f16vec4 c, f16vec4 dest)
{
    if (fc_blend_function != 26u && fc_blend_function != 61u) return c;
    f16vec4 blended = fc_blend_function == 26u ? uber_plus_darker(c, dest) : uber_plus_lighter(c, dest);
    blended.w = saturate_half(blended.w);
    return blended;
}

// Texture function 63, 64, 65, 67 or 68 (uber_sdf_effect) through the blend function: 43 reads the matrix at the Uniform's +96 (the
// GEPs `i32 1, i64 0` and `i64 5`: five half4 columns, then clamp and preserve_hue); 26 and 61 are above; 63 (none) returns the colour. Every
// fragment blend's result meets at %3203, whose alpha is saturated (%3206 = air.saturate.f16 of %3204's w): the colour
// a key/fill highlight gives (its alpha the two lobes' sum, above 1 where they meet) blends into an alpha of at most 1.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_sdf_effect_blended(vec2 texcoord0A, f16vec4 dest)
{
    f16vec4 c = uber_sdf_effect(texcoord0A);
    if (fc_blend_function != 43u) return uber_blend_plain(c, dest);
    f16vec4 blended = vibrant_color_matrix_sover(c, dest, uber_uniforms.blend_args[0], uber_uniforms.blend_args[1],
                                                 uber_uniforms.blend_args[2], uber_uniforms.blend_args[3],
                                                 uber_uniforms.blend_args[4], uber_uniforms.blend_args[5].x,
                                                 uber_uniforms.blend_args[5].y);
    blended.w = saturate_half(blended.w);
    return blended;
}

#endif
