// fixed_frag_lph_cph (default.metallib on 26B131, QuartzCore.default_mod237) as fragment program 1 instantiates it for the
// base level of the blur pyramid (Context::create_variable_blur_mip_surface): texture function 1 (the result is image 0),
// image 0's coordinate function 5 (fast_clamp of the coordinate into the low and high corners of its arguments), filter 0
// (one air.sample_texture_2d with the lod bias), blend 63 (none), no premultiply, no noise, no EDR or HDR stage. The
// function's other instances, and its fc_unbounded_range branch, are not ported.
//
// Bindings: `u` (CA::OGL::Metal::Uniform, 272 bytes) fragment buffer(1) (33), its field 8 (offset 192) the coordinate
// function's arguments; `lod_bias` fragment buffer(2) (34); `img_tex_0A` texture(3) (67); `img_samp_0` sampler(0) (192).
#version 450
#extension GL_EXT_shader_explicit_arithmetic_types_float16 : require

layout(location = 0) in vec2 texcoord0;
layout(location = 0) out vec4 color;

layout(std430, binding = 33) readonly buffer Uniform
{
    layout(offset = 192) vec4 coord_function_args;
} u;

layout(std430, binding = 34) readonly buffer LodBias
{
    float lod_bias;
};

layout(binding = 67) uniform texture2D img_tex_0A;
layout(binding = 192) uniform sampler img_samp_0;

//@re D QuartzCore fixed_frag_lph_cph
void main()
{
    const vec2 coord = clamp(texcoord0, u.coord_function_args.xy, u.coord_function_args.zw);
    const f16vec4 image0 = f16vec4(texture(sampler2D(img_tex_0A, img_samp_0), coord, lod_bias));
    color = vec4(image0);
}
