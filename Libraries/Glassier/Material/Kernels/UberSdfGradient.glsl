// Texture function 61 of the uber fragment function (fixed_frag_lph_cph, QuartzCore.default_mod237 on 26B131): the
// gradient of a CASDFGradientEffect as CA::OGL::SDFNode::apply's effect 3 draws it (the tint group's gradient). The
// texture function switch (`switch i8 %98`) calls `UberShader<half,half>::sdf_gradient(image0, img_tex_1A, params, colour)`:
// the field of image 0 (UberSdfEffect.glsl's uber_image0: a sampled field surface or the analytic field of image function
// 20, 21 or 22) picks a texel of the colour map (Gradient::create_color_map's 256 x 1 half4, Material/Tint/ColorMap.h) by its
// distance between the gradient's first and last location, times the node's colour, times the coverage of the distance
// past the last location. The map is image 1's plane A (texture(4)): create_function_constants and MetalContext::draw give
// texture function 61 two images, and the map bind_image binds lands on image 1 (state_image_texture_unit). It is sampled
// with the function's constexpr sampler (__air_sampler_state.146: clamp to edge, linear, not mipmapped).
//
// The Uniform's union at 208 is sdf_gradient's (air.struct_type_info !63): a float4 at 208 (Context+176: the effect
// offset, the first location, the last, -1 / (last - first)) and a half4 at 224 (Context+256: the colour), loaded as the
// GEPs `i32 9, i32 0, i32 0` and `i32 1`. UberSdfEffect.glsl's block reads the union as half4s; this file reads the same
// buffer through a second block of its own (two views of binding 33, as the union is two layouts of one Metal struct).
//
// Blend 42 (`backdrop_aware_vibrant_color_matrix_sover`) is the backdrop-aware compositing vibrant colour matrix: a layer
// whose vibrantColorMatrix filter has inputBackdropAware is reduced to a filter of type 61, which prepare_compositing_filter
// gives the blend 42 and type 780's record (Material/Tint/TintDraw.h). It reads the backdrop (%311: dest_1, the memoryless
// attachment 1, through framebuffer fetch: blend 42 sets fc_memoryless_backdrop) and the destination (%341: dest_0).
//
// Bindings (Metal's indices): `uniforms` buffer(1) (33), `img_tex_1A` texture(4) (68, a combined sampler2D whose sampler is
// the constexpr one above), the field's as UberSdfEffect.glsl. Specialization constants 28 (fc_texture_function, 61), 47
// (fc_image_function0) and 29 (fc_blend_function, 63, 42 or 43).
//
// The includer opens the file with `#version 450` and the extensions GlassHalf.glsl names.

#ifndef UBER_SDF_GRADIENT_GLSL
#define UBER_SDF_GRADIENT_GLSL

#include "UberVibrantColorMatrix.glsl"

layout(std430, binding = 33) readonly buffer UberGradientUniform
{
    layout(offset = 208) vec4 params;
    layout(offset = 224) f16vec4 color;
} uber_gradient;

layout(binding = 68) uniform sampler2D img_tex_1A;

// %5..%32: the distance -src.x less the offset (float), the map's coordinate (d + first) * -1 / (last - first) at row 0.5,
// the texel times the colour (half); the coverage saturate((d + last) / saturate(max(fwidth, 1e-4)) + 0.5) times src.w,
// narrowed to half, scales the texel.
//@re D QuartzCore _ZN10UberShaderIDhDhE12sdf_gradientEDv4_DhN5metal9texture2dIDhLNS2_6accessE0ELNS2_16memory_coherenceE0EvEEDv4_fS1_
f16vec4 sdf_gradient(f16vec4 src, vec4 p, f16vec4 color)
{
    float d = float(-src.x) - p.x;                                            // %6..%9
    float u = (d + p.y) * p.w;                                                // %12, %13
    f16vec4 ramp = f16vec4(texture(img_tex_1A, vec2(u, 0.5))) * color;       // %15..%17
    float e = d + p.z;                                                        // %19
    float width = clamp(max(fwidthFine(e), kSdfEdgeWidthFloor), 0.0, 1.0);    // %20..%22
    float16_t coverage = float16_t(clamp(e / width + 0.5, 0.0, 1.0) * float(src.w)); // %24..%29
    return ramp * f16vec4(coverage);                                          // %30..%32
}

// Image 0 and texture function 61.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_sdf_gradient(vec2 texcoord0A)
{
    return sdf_gradient(uber_image0(texcoord0A), uber_gradient.params, uber_gradient.color);
}

// Texture function 61 through blend 42, which reads the matrix at the Uniform's +96 (the GEPs `i32 1, i64 0` and `i64 5`, as
// blend 43); the blend's result meets the others at %3203, whose alpha is saturated.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_sdf_gradient_blended(vec2 texcoord0A, f16vec4 dest, f16vec4 backdrop)
{
    f16vec4 c = uber_sdf_gradient(texcoord0A);
    f16vec4 blended = backdrop_aware_vibrant_color_matrix_sover(
        c, backdrop, dest, uber_uniforms.blend_args[0], uber_uniforms.blend_args[1], uber_uniforms.blend_args[2],
        uber_uniforms.blend_args[3], uber_uniforms.blend_args[4], uber_uniforms.blend_args[5].x, uber_uniforms.blend_args[5].y);
    blended.w = saturate_half(blended.w);
    return blended;
}

// Texture function 61 through blend 43, which ImagingNode::render puts in 42's place with nothing under the target, or a plain one.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_sdf_gradient_vibrant(vec2 texcoord0A, f16vec4 dest)
{
    f16vec4 c = uber_sdf_gradient(texcoord0A);
    if (fc_blend_function != 43u) return uber_blend_plain(c, dest);
    f16vec4 blended = vibrant_color_matrix_sover(c, dest, uber_uniforms.blend_args[0], uber_uniforms.blend_args[1],
                                                 uber_uniforms.blend_args[2], uber_uniforms.blend_args[3],
                                                 uber_uniforms.blend_args[4], uber_uniforms.blend_args[5].x,
                                                 uber_uniforms.blend_args[5].y);
    blended.w = saturate_half(blended.w);
    return blended;
}

#endif
