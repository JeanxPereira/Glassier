// The draw of a vibrantColorMatrix filter without inputBackdropAware (UberVibrantColorMatrix.glsl): fixed_frag_lph_cph for
// texture function 53 (specialization constant 28) over the filter's source surface (image function 0) or the target
// itself (image function 42, specialization constant 47), color(0) of the draw. The destination colour Apple's function
// reads through framebuffer fetch is the colour attachment read as input attachment 0 (binding 1, Vulkan 1.4's dynamic
// rendering local read).
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "UberVibrantColorMatrix.glsl"

layout(input_attachment_index = 0, binding = 1) uniform subpassInput dest_0;
layout(location = 0) in vec2 texcoord0;
layout(location = 0) out vec4 color;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    color = vec4(uber_vibrant_color_matrix(texcoord0, f16vec4(subpassLoad(dest_0))));
}
