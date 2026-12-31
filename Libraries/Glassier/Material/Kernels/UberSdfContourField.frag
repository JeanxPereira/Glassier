// The contour gradient (UberSdfContour.glsl uber_sdf_contour): fixed_frag_lph_cph for texture function 62 (specialization
// constant 28), a field surface (image function 0: img_tex_0A, the surface bind_filter_surface bound at unit 0), the
// second coordinate the effect layer's rect as map_ gives it. Normal source-over is the pipeline's.
#version 450
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require
#extension GL_EXT_shader_16bit_storage : require
#extension GL_EXT_spirv_intrinsics : require

#include "UberSdfContour.glsl"

layout(location = 0) in vec2 texcoord0;
layout(location = 1) in vec2 texcoord1;
layout(location = 0) out vec4 color;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    color = vec4(uber_sdf_contour(texcoord0, texcoord1));
}
