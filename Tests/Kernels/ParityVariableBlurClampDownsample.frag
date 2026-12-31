// The parity entry of variable_blur_clamp_downsample_frag_lph (VariableBlurDownsample.glsl): the kernel's texture coordinate is read from `parity_inputs` (RGBA
// float32, one texel per pixel) at the pixel, so the GPU gets exactly the value Apple's kernel got on the CPU.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "VariableBlurDownsample.glsl"

layout(binding = 0) uniform sampler2D parity_inputs;
layout(location = 0) out vec4 parity_color;

void main()
{
    vec4 t = texelFetch(parity_inputs, ivec2(gl_FragCoord.xy), 0);
    parity_color = vec4(variable_blur_clamp_downsample_frag_lph(t.xy));
}
