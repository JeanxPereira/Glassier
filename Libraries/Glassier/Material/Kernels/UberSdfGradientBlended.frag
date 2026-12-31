// The tint group's gradient through the backdrop-aware vibrant colour matrix as a Metal context draws it
// (UberSdfGradient.glsl uber_sdf_gradient_blended): fixed_frag_lph_cph for texture function 61 (specialization constant
// 28) over the analytic field of image function 20, 21 or 22 (specialization constant 47), through blend function 42
// (specialization constant 29), backdrop_aware_vibrant_color_matrix_sover. Apple's function reads two colour attachments
// through framebuffer fetch: the destination (dest_0, attachment 0) and the backdrop (dest_1, the memoryless attachment 1);
// here they are input attachments 0 (binding 1) and 1 (binding 4, the vertex function's buffers holding 2 and 3), Vulkan
// 1.4's dynamic rendering local read. The backdrop attachment is written back as it is read (location 1), so the pass's two
// attachments share one blend state (without the independentBlend feature) and the backdrop keeps its pixels.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#define UBER_SDF_EFFECT_ANALYTIC
#include "UberSdfGradient.glsl"

layout(input_attachment_index = 0, binding = 1) uniform subpassInput dest_0;
layout(input_attachment_index = 1, binding = 4) uniform subpassInput dest_1;
layout(location = 0) in vec2 texcoord0;
layout(location = 0) out vec4 color;
layout(location = 1) out vec4 backdrop_kept;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    const vec4 backdrop = subpassLoad(dest_1);
    color = vec4(uber_sdf_gradient_blended(texcoord0, f16vec4(subpassLoad(dest_0)), f16vec4(backdrop)));
    backdrop_kept = backdrop;
}
