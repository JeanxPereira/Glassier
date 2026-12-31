// The parity entry of uber_sdf_gradient_blended (UberSdfGradient.glsl): texture function 61 through blend 42. The
// texture coordinate comes from `parity_inputs`, the render target's colour (dest_0) from `parity_inputs2` and the
// backdrop attachment's (dest_1) from `parity_inputs3` (each RGBA float32, one texel per pixel); the texture function,
// image 0's function and the blend are the specialization constants 28, 47 and 29 the case's manifest gives.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "UberSdfGradient.glsl"

layout(binding = 0) uniform sampler2D parity_inputs;
layout(binding = 1) uniform sampler2D parity_inputs2;
layout(binding = 2) uniform sampler2D parity_inputs3;
layout(location = 0) out vec4 parity_color;

void main()
{
    vec4 t = texelFetch(parity_inputs, ivec2(gl_FragCoord.xy), 0);
    vec4 d = texelFetch(parity_inputs2, ivec2(gl_FragCoord.xy), 0);
    vec4 b = texelFetch(parity_inputs3, ivec2(gl_FragCoord.xy), 0);
    parity_color = vec4(uber_sdf_gradient_blended(t.xy, f16vec4(d), f16vec4(b)));
}
