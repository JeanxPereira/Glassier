// The Vulkan entry of variable_blur_clamp_downsample_frag_lph (VariableBlurDownsample.glsl): the kernel's input is the vertex stage's interpolant.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "VariableBlurDownsample.glsl"

layout(location = 0) in vec2 texcoord0;
layout(location = 0) out vec4 color;

//@own: the fragment entry point; Metal returns the kernel's half4 to render target 0, a Vulkan entry writes its output
void main()
{
    color = vec4(variable_blur_clamp_downsample_frag_lph(texcoord0));
}
