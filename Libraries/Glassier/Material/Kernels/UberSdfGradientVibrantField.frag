// UberSdfGradientVibrant.frag over a field surface: image function 0 (specialization constant 47), a sample of `img_tex_0A`, the surface
// bind_filter_surface bound at unit 0, as UberSdfGradientBlendedField.frag samples it.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "UberSdfGradient.glsl"

layout(input_attachment_index = 0, binding = 1) uniform subpassInput dest_0;
layout(location = 0) in vec2 texcoord0;
layout(location = 0) out vec4 color;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    color = vec4(uber_sdf_gradient_vibrant(texcoord0, f16vec4(subpassLoad(dest_0))));
}
