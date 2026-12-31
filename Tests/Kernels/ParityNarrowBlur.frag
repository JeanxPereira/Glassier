// The parity entry of NarrowBlur.glsl: the kernel's per-pixel arguments are read from `parity_inputs` (RGBA float32, one texel per
// pixel, the arguments in the kernel's order) at the pixel, so the GPU gets exactly the values Apple's kernel got on the CPU.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "NarrowBlur.glsl"

layout(constant_id = 0) const int kWidth = 7;

layout(binding = 0) uniform sampler2D parity_inputs;
layout(location = 0) out vec4 parity_color;

void main()
{
    vec4 t = texelFetch(parity_inputs, ivec2(gl_FragCoord.xy), 0);
    parity_color = vec4(narrow_blur_frag_lph(kWidth, t.xy));
}
