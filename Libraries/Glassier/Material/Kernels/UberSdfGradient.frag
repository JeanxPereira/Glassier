// The tint group's gradient as a Metal context draws it (UberSdfGradient.glsl uber_sdf_gradient): fixed_frag_lph_cph for
// texture function 61 (specialization constant 28) over the analytic field of image function 20, 21 or 22 (specialization
// constant 47) of an inlined element, without a blend (specialization constant 29: 63). The colour map is img_tex_1A
// (binding 68).
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#define UBER_SDF_EFFECT_ANALYTIC
#include "UberSdfGradient.glsl"

layout(location = 0) in vec2 texcoord0;
layout(location = 0) out vec4 color;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    color = vec4(uber_sdf_gradient(texcoord0));
}
