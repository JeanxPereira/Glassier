// fixed_vert_lph_spc (default.metallib on 26B131, QuartzCore.default_mod233) as fragment program 1, the uber copy, draws it:
// the function constants fc_generic false, fc_vertex_layout 0, fc_perspective false, fc_texcoord_count0 1 and
// fc_texcoord_count1 0. Its static initializer then gives vtx_attr_has_texcoords and fc_has_texture_matrix true,
// vry_has_texcoord0A true and every other varying false, and every `_per` varying false (no perspective): the function is
// the projection of the position and the first texture coordinate through the first texture matrix, written to the
// non-perspective slot. The point size, the second coordinate, the chroma matrix and the colour (not read by the copy) are
// the other instances' and are not ported.
//
// Bindings: `mvp_matrix` vertex buffer(2) (2), the texture matrix vertex buffer(3) (3), float4 per image.
#version 450

layout(location = 0) in vec4 position;
layout(location = 1) in vec2 texcoord0_in;
layout(location = 0) out vec2 texcoord0;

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
}
