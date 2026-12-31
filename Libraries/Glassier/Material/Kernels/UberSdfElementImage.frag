// An SDF element drawn from its contents into its group's field (UberSdfElement.glsl uber_sdf_element): fixed_frag_lph_cph for
// texture function 1 over image function 46 (specialization constant 47), a sample of `img_tex_0A` through sdf_rgba_image, through
// blend function 58, 59 or 63 (specialization constant 29). The field drawn so far is input attachment 0 (binding 1), as
// UberSdfElement.frag reads it.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "UberSdfElement.glsl"

layout(input_attachment_index = 0, binding = 1) uniform subpassInput dest_0;
layout(location = 0) in vec2 texcoord0;
layout(location = 0) out vec4 color;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    color = vec4(uber_sdf_element(texcoord0, f16vec4(subpassLoad(dest_0))));
}
