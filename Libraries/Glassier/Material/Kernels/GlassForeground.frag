// The Vulkan entry of GlassForeground.glsl: the kernel's inputs are the vertex stage's interpolants.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "GlassForeground.glsl"

layout(location = 0) in vec2 in_texcoord0;
layout(location = 1) in vec2 in_texcoord1;
layout(location = 0) out vec4 out_color;

//@own: the Vulkan entry point; Metal returns the kernel's half4 to render target 0
void main()
{
    out_color = vec4(glass_foreground_lph(in_texcoord0, in_texcoord1));
}
