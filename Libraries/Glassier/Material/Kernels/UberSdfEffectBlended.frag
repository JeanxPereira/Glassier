// The key/fill highlight as a Metal context draws it (UberVibrantColorMatrix.glsl uber_sdf_effect_blended): fixed_frag_lph_cph
// for texture function 67 or 68 (specialization constant 28) over the analytic field of image function 20, 21 or 22
// (specialization constant 47), through blend function 43 (specialization constant 29), vibrant_color_matrix_sover, which
// reads the destination. The destination colour Apple's function reads through framebuffer fetch is the colour attachment
// read as input attachment 0 (binding 1, Vulkan 1.4's dynamic rendering local read), as UberVibrantColorMatrix.frag reads it.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#define UBER_SDF_EFFECT_ANALYTIC
#include "UberVibrantColorMatrix.glsl"

layout(input_attachment_index = 0, binding = 1) uniform subpassInput dest_0;
layout(location = 0) in vec2 texcoord0;
layout(location = 0) out vec4 color;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    color = vec4(uber_sdf_effect_blended(texcoord0, f16vec4(subpassLoad(dest_0))));
}
