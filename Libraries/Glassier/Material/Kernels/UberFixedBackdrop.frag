// fixed_frag_lph_cph as the layer graph draws it through blend 42 (UberFixed.glsl): the destination and the backdrop, which
// Apple's function reads through framebuffer fetch (blend 42 sets fc_memoryless_backdrop, TintGroup26B131.md "Blend 42's
// inputs and placement"), are input attachments 0 (binding 1) and 1 (binding 4, the vertex function's buffers holding 2 and
// 3), Vulkan 1.4's dynamic rendering local read. The backdrop attachment is written back as it is read (location 1), so
// the pass's two attachments share one blend state (without the independentBlend feature) and the backdrop keeps its pixels.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "UberFixed.glsl"

layout(input_attachment_index = 0, binding = 1) uniform subpassInput dest_0;
layout(input_attachment_index = 1, binding = 4) uniform subpassInput dest_1;
layout(location = 0) noperspective in vec2 texcoord0;
layout(location = 1) noperspective in vec2 texcoord1;
layout(location = 2) noperspective in vec4 vertex_color;
layout(location = 0) out vec4 color;
layout(location = 1) out vec4 backdrop_kept;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    const vec4 backdrop = subpassLoad(dest_1);
    color = vec4(uber_fixed(texcoord0, texcoord1, f16vec4(vertex_color), f16vec4(subpassLoad(dest_0)), f16vec4(backdrop)));
    backdrop_kept = backdrop;
}
