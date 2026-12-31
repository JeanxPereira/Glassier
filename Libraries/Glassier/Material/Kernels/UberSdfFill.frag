// The tint group's destIn fill as a Metal context draws it over an inlined element (UberSdfFill.glsl uber_sdf_fill):
// fixed_frag_lph_cph for texture function 60 (specialization constant 28) over the analytic field of image function 20, 21
// or 22 (specialization constant 47), the fragment's blend 63 (specialization constant 29): destIn is the pipeline's.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#define UBER_SDF_EFFECT_ANALYTIC
#include "UberSdfFill.glsl"

layout(location = 0) in vec2 texcoord0;
layout(location = 0) out vec4 color;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    color = vec4(uber_sdf_fill(texcoord0));
}
