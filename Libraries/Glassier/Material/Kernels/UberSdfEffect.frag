// The draw of an SDF effect of the key/fill highlight (UberSdfEffect.glsl): fixed_frag_lph_cph for texture function 67 or
// 68 (specialization constant 28) over one sampled field image or the analytic field of image function 20, 21 or 22
// (specialization constant 47), color(0) of the draw.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "UberSdfEffect.glsl"

layout(location = 0) in vec2 texcoord0;
layout(location = 0) out vec4 color;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    color = vec4(uber_sdf_effect(texcoord0));
}
