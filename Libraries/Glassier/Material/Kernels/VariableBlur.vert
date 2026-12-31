// variable_blur_vert_lph (default.metallib on 26B131, QuartzCore.default_mod146): the vertex function of fragment shader
// type 6, which the texture kernels glass_background_*_lph and glass_foreground_lph are drawn with. The position goes
// through the projection `mvp_matrix` (vertex buffer(2)); each texture coordinate through its unit's texture matrix
// (`texmat`, buffer(3): the IR reads two float4s, the draw state's +0x60 and +0x70, scale in xy and offset in zw).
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

layout(std430, binding = 3) readonly buffer TextureMatrices
{
    vec4 texmat[2];
};

//@re D QuartzCore variable_blur_vert_lph
void main()
{
    gl_Position = ((mvp_matrix[1] * position.y + mvp_matrix[0] * position.x) + mvp_matrix[2] * position.z) +
                  mvp_matrix[3] * position.w;
    texcoord0 = texmat[0].xy * texcoord0_in + texmat[0].zw;
    texcoord1 = texmat[1].xy * texcoord1_in + texmat[1].zw;
}
