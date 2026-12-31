// sdf_filter_vert_lph (default.metallib on 26B131, QuartzCore.default_mod147): the vertex function of fragment shader type 7,
// which the field kernels glass_background_sdf_*_lph and glass_foreground_sdf_lph are drawn with. The position goes through
// the projection `mvp_matrix` (vertex buffer(2)); the field's coordinate `sdf_uv` (attribute 1) and the source's normalized
// coordinate `src_uv` (attribute 2), both written by emit_sdf_bounds, pass through. The texture matrix argument (buffer(3))
// is declared unused by the IR and is not bound here.
#version 450

layout(location = 0) in vec4 position;
layout(location = 1) in vec2 sdf_uv_in;
layout(location = 2) in vec2 src_uv_in;
layout(location = 0) out vec2 sdf_uv;
layout(location = 1) out vec2 src_uv;

layout(std430, binding = 2) readonly buffer MvpMatrix
{
    mat4 mvp_matrix;
};

//@re D QuartzCore sdf_filter_vert_lph
void main()
{
    gl_Position = ((mvp_matrix[1] * position.y + mvp_matrix[0] * position.x) + mvp_matrix[2] * position.z) +
                  mvp_matrix[3] * position.w;
    sdf_uv = sdf_uv_in;
    src_uv = src_uv_in;
}
