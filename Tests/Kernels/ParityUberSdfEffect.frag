// The parity entry of UberSdfEffect.glsl: the uber function's interpolated texture coordinate (texcoord0A_lin) is read from
// `parity_inputs` (RGBA float32, one texel per pixel) at the pixel, so the GPU gets exactly the values Apple's function got on
// the CPU. The texture function and image 0's function are the specialization constants 28 and 47 the case's manifest gives.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "UberSdfEffect.glsl"

layout(binding = 0) uniform sampler2D parity_inputs;
layout(location = 0) out vec4 parity_color;

void main()
{
    vec4 t = texelFetch(parity_inputs, ivec2(gl_FragCoord.xy), 0);
    parity_color = vec4(uber_sdf_effect(t.xy));
}
