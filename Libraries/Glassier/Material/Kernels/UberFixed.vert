// fixed_vert_lph_spc (default.metallib on 26B131, QuartzCore.default_mod233) as the layer graph draws it: fc_generic false,
// fc_vertex_layout 0 (the 48-byte vertex: position float4 at 0, texcoord0 float2 at 16, texcoord1 float2 at 24, colour half4
// at 32), fc_perspective false, two texcoords: the projection of the position, each texcoord through its texture matrix
// (vertex buffer 3, one float4 per image: scale xy, offset zw), and the colour, all written to the non-perspective slots.
// The point size and the chroma matrix are the other instances' and are not ported.
//
// Bindings: `mvp_matrix` vertex buffer(2) (2), the texture matrices vertex buffer(3) (3).
#version 450

layout(location = 0) in vec4 position;
layout(location = 1) in vec2 texcoord0_in;
layout(location = 2) in vec2 texcoord1_in;
layout(location = 3) in vec4 color_in;
layout(location = 0) noperspective out vec2 texcoord0;
layout(location = 1) noperspective out vec2 texcoord1;
layout(location = 2) noperspective out vec4 color;

layout(std430, binding = 2) readonly buffer MvpMatrix
{
    mat4 mvp_matrix;
};

layout(std430, binding = 3) readonly buffer TextureMatrices
{
    vec4 texture_matrix[2];
};

//@re D QuartzCore fixed_vert_lph_spc
void main()
{
    gl_Position = ((mvp_matrix[1] * position.y + mvp_matrix[0] * position.x) + mvp_matrix[2] * position.z) +
                  mvp_matrix[3] * position.w;
    texcoord0 = texture_matrix[0].xy * texcoord0_in + texture_matrix[0].zw;
    texcoord1 = texture_matrix[1].xy * texcoord1_in + texture_matrix[1].zw;
    color = color_in;
}
