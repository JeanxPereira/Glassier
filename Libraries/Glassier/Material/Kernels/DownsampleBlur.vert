// downsample_blur_vert_lph (default.metallib on 26B131, QuartzCore.default_mod144): the vertex function of fragment shader
// type 5 (fragment_shader_type_info), which kernels 39 and 40 (VariableBlurDownsample.glsl) are drawn with. The position goes
// through the projection `mvp_matrix` (vertex buffer(2), a column-major float4x4), the first texture coordinate through the
// texture matrix `texmat0` (vertex buffer(3): scale xy, offset zw). The vertex colour (attribute 3) is declared unused by the
// IR and is not read here.
//
// Bindings: the vertex buffers keep Metal's indices (buffer(2) is 2, buffer(3) is 3); attributes 0 (float4 position at 0)
// and 1 (float2 texcoord0 at 16) of the context's 48-byte vertex.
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
    vec4 texmat0;
};

//@re D QuartzCore downsample_blur_vert_lph
void main()
{
    // The IR's sum: (c1 * y + c0 * x) + c2 * z + c3 * w.
    gl_Position = ((mvp_matrix[1] * position.y + mvp_matrix[0] * position.x) + mvp_matrix[2] * position.z) +
                  mvp_matrix[3] * position.w;
    texcoord0 = texmat0.xy * texcoord0_in + texmat0.zw;
}
