// The Vulkan entry of NarrowBlur.glsl: the kernel's input is the vertex stage's interpolant; the kernel's width (7, 11, 15, 19,
// 23 or 27) is specialization constant 0, which the backend sets from the texture function (33..38).
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "NarrowBlur.glsl"

layout(constant_id = 0) const int kWidth = 7;

layout(location = 0) in vec2 texcoord0;
layout(location = 0) out vec4 color;

//@own: the fragment entry point; Metal returns the kernel's half4 to render target 0, a Vulkan entry writes its output
void main()
{
    color = vec4(narrow_blur_frag_lph(kWidth, texcoord0));
}
