// The tint group's destIn fill over a field surface (an SDF layer of two elements or more; UberSdfFill.glsl uber_sdf_fill):
// fixed_frag_lph_cph for texture function 60 (specialization constant 28), image function 0 (specialization constant 47: a
// sample of `img_tex_0A`, the surface bind_filter_surface bound at unit 0, with `img_samp_0` and the lod bias), the
// fragment's blend 63 (specialization constant 29): destIn is the pipeline's.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "UberSdfFill.glsl"

layout(location = 0) in vec2 texcoord0;
layout(location = 0) out vec4 color;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    color = vec4(uber_sdf_fill(texcoord0));
}
