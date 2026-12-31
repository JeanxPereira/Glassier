// fixed_frag_lph_cph as the layer graph draws it without reading the destination (UberFixed.glsl): the blend is the
// pipeline's (lifted) or none.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "UberFixed.glsl"

layout(location = 0) noperspective in vec2 texcoord0;
layout(location = 1) noperspective in vec2 texcoord1;
layout(location = 2) noperspective in vec4 vertex_color;
layout(location = 0) out vec4 color;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    color = vec4(uber_fixed(texcoord0, texcoord1, f16vec4(vertex_color), f16vec4(0.0hf), f16vec4(0.0hf)));
}
