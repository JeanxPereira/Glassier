// The tint group's gradient over a field surface (an SDF layer of two elements or more) through the backdrop-aware vibrant
// colour matrix (UberSdfGradient.glsl uber_sdf_gradient_blended): fixed_frag_lph_cph for texture function 61
// (specialization constant 28), image function 0 (specialization constant 47: a sample of `img_tex_0A`, the surface
// bind_filter_surface bound at unit 0, with `img_samp_0` and the lod bias; the colour map then binds at unit 1, image 1's
// plane A, img_tex_1A), through blend function 42 (specialization constant 29). The destination and the backdrop are read
// and the backdrop written back as UberSdfGradientBlended.frag does: input attachments 0 (binding 1) and 1 (binding 4).
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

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
