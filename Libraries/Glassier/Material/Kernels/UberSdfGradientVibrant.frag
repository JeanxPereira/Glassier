// The gradient of a tint group that only passes through, straight onto the window (UberSdfGradient.glsl uber_sdf_gradient_vibrant): with no
// surface under the target ImagingNode::render turns blend 42 into 43, vibrant_color_matrix_sover, which reads the destination as
// UberSdfEffectBlended.frag reads it (input attachment 0, binding 1). Texture function 61 (specialization constant 28) over the analytic
// field of image function 20, 21 or 22 (47).
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#define UBER_SDF_EFFECT_ANALYTIC
#include "UberSdfGradient.glsl"

layout(input_attachment_index = 0, binding = 1) uniform subpassInput dest_0;
layout(location = 0) in vec2 texcoord0;
layout(location = 0) out vec4 color;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    color = vec4(uber_sdf_gradient_vibrant(texcoord0, f16vec4(subpassLoad(dest_0))));
}
