// The key/fill highlight of an SDF layer of two elements or more as a Metal context draws it (UberVibrantColorMatrix.glsl
// uber_sdf_effect_blended): fixed_frag_lph_cph for texture function 67 or 68 (specialization constant 28) over a field
// surface, image function 0 (specialization constant 47: a sample of `img_tex_0A`, the surface bind_filter_surface bound
// at unit 0, with `img_samp_0` and the lod bias), through blend function 43 (specialization constant 29),
// vibrant_color_matrix_sover, which reads the destination as UberSdfEffectBlended.frag reads it: input attachment 0
// (binding 1).
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "UberVibrantColorMatrix.glsl"

layout(input_attachment_index = 0, binding = 1) uniform subpassInput dest_0;
layout(location = 0) in vec2 texcoord0;
layout(location = 0) out vec4 color;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    color = vec4(uber_sdf_effect_blended(texcoord0, f16vec4(subpassLoad(dest_0))));
}
