// The parity entry of uber_sdf_element (UberSdfElement.glsl): an SDF element drawn into its group's field with blend
// function 58 or 59. The texture coordinate (texcoord0A_lin) comes from `parity_inputs` and the field drawn so far (dest_0,
// which Apple's function reads through framebuffer fetch) from `parity_inputs2` (both RGBA float32, one texel per pixel);
// the texture function, image 0's function and the blend are the specialization constants 28, 47 and 29 the case's
// manifest gives.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#define UBER_SDF_EFFECT_ANALYTIC
#include "UberSdfElement.glsl"

layout(binding = 0) uniform sampler2D parity_inputs;
layout(binding = 1) uniform sampler2D parity_inputs2;
layout(location = 0) out vec4 parity_color;

void main()
{
    vec4 t = texelFetch(parity_inputs, ivec2(gl_FragCoord.xy), 0);
    vec4 d = texelFetch(parity_inputs2, ivec2(gl_FragCoord.xy), 0);
    parity_color = vec4(uber_sdf_element(t.xy, f16vec4(d)));
}
