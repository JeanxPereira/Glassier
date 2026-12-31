// fixed_vert_lph_spc (QuartzCore.default_mod233 on 26B131) as the contour gradient draws it: the position, the first texture
// coordinate through the first texture matrix (the field's, as UberCopy.vert) and the second, the effect layer's rect that
// GradientContourRectState::map_ wrote into the vertex (+24), passed on: texture function 62 binds no second image, so no
// second texture matrix applies to it.
#version 450

layout(location = 0) in vec4 position;
layout(location = 1) in vec2 texcoord0_in;
layout(location = 2) in vec2 texcoord1_in;
layout(location = 0) out vec2 texcoord0;
layout(location = 1) out vec2 texcoord1;

layout(std430, binding = 2) readonly buffer MvpMatrix
{
    mat4 mvp_matrix;
};

layout(std430, binding = 3) readonly buffer TextureMatrix
{
    vec4 texture_matrix0;
};

//@re D QuartzCore fixed_vert_lph_spc
void main()
{
    gl_Position = ((mvp_matrix[1] * position.y + mvp_matrix[0] * position.x) + mvp_matrix[2] * position.z) +
                  mvp_matrix[3] * position.w;
    texcoord0 = texture_matrix0.xy * texcoord0_in + texture_matrix0.zw;
    texcoord1 = texcoord1_in;
}
