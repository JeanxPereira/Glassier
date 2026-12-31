// QuartzCore's texture functions 39 (variable_blur_downsample_frag_lph) and 40 (variable_blur_clamp_downsample_frag_lph),
// default.metallib on 26B131: one level of a variable blur's pyramid from the level above, the 13 taps of a ring summed with
// the weights of their ring. The taps are the centre, the points 1.9600850 texels off it along the axes and the diagonals (so
// a linear sample covers two texels) and the points 3.9206760 texels off it along the axes. Kernel 39 reads the level `u.lod`
// of the pyramid; kernel 40 reads its one-level source at the implicit level, each coordinate kept inside the rectangle
// `u.clamp_rect` (the low corner, then the high). Apple writes both as instances of `variable_blur_downsample_base<clamped>`;
// here each kernel carries its instance. The sums are in half where the IR's are.
//
// Bindings (Metal index i: buffer 32 + i, texture 64 + i): texture0 is texture(3) (67), with the module's constexpr sampler
// (clamp_to_zero, linear min and mag, nearest mip; the kernels' sampler0 argument is not read); u
// (VariableBlurDownsampleUniforms, 32 bytes) is buffer(1) (33); edr_scale buffer(6) is not read. VariableBlurDownsample.frag
// and VariableBlurClampDownsample.frag are the Vulkan entries; the includer opens the file with #version 450 and its extension
// lines.

#ifndef VARIABLE_BLUR_DOWNSAMPLE_GLSL
#define VARIABLE_BLUR_DOWNSAMPLE_GLSL

// Metal's half rounds to nearest even in every operation; Vulkan leaves 16-bit rounding to the implementation unless the shader
// asks for RoundingModeRTE (execution mode 4462, width 16, capability 4467).
spirv_execution_mode(capabilities = [4467], 4462, 16);

// VariableBlurDownsampleUniforms, as the kernels' air.struct_type_info lays it out: float source_level at 0, float dx at 4,
// float dy at 8, float _unused at 12, float4 clamp at 16.
layout(std430, binding = 33) readonly buffer VariableBlurDownsampleUniforms
{
    layout(offset = 0) float lod;
    layout(offset = 4) float texel_x;
    layout(offset = 8) float texel_y;
    layout(offset = 16) vec4 clamp_rect;
} u;

layout(binding = 67) uniform sampler2D texture0;

// The offsets, in texels: the IR's float constants 0x407AEC5B and 0x3FFAE411 (and their negatives).
const float kFar = 3.9206759929656982;
const float kNear = 1.9600850343704224;

//@re D QuartzCore _Z29variable_blur_downsample_baseILb0EEDv4_Dh20VertexDownBlurOutputN5metal9texture2dIDhLNS2_6accessE0ELNS2_16memory_coherenceE0EvEENS2_7samplerERU11MTLconstantK30VariableBlurDownsampleUniformsRU11MTLconstantKDh
f16vec4 variable_blur_downsample_frag_lph(vec2 texcoord0)
{
    const float dx = u.texel_x;
    const float dy = u.texel_y;
    const float lod = u.lod;
    f16vec4 far_left = f16vec4(textureLod(texture0, vec2(dx * -kFar, 0.0) + texcoord0, lod));
    f16vec4 up_left = f16vec4(textureLod(texture0, vec2(dx * -kNear, dy * -kNear) + texcoord0, lod));
    f16vec4 left = f16vec4(textureLod(texture0, vec2(dx * -kNear, 0.0) + texcoord0, lod));
    f16vec4 down_left = f16vec4(textureLod(texture0, vec2(dx * -kNear, dy * kNear) + texcoord0, lod));
    f16vec4 far_up = f16vec4(textureLod(texture0, vec2(0.0, dy * -kFar) + texcoord0, lod));
    f16vec4 up = f16vec4(textureLod(texture0, vec2(0.0, dy * -kNear) + texcoord0, lod));
    f16vec4 centre = f16vec4(textureLod(texture0, texcoord0, lod)) * f16vec4(0.10546875hf);
    f16vec4 down = f16vec4(textureLod(texture0, vec2(0.0, dy * kNear) + texcoord0, lod));
    f16vec4 far_down = f16vec4(textureLod(texture0, vec2(0.0, dy * kFar) + texcoord0, lod));
    f16vec4 up_right = f16vec4(textureLod(texture0, vec2(dx * kNear, dy * -kNear) + texcoord0, lod));
    f16vec4 right = f16vec4(textureLod(texture0, vec2(dx * kNear, 0.0) + texcoord0, lod));
    f16vec4 down_right = f16vec4(textureLod(texture0, vec2(dx * kNear, dy * kNear) + texcoord0, lod));
    f16vec4 far_right = f16vec4(textureLod(texture0, vec2(dx * kFar, 0.0) + texcoord0, lod));
    f16vec4 near_axes = (((up + left) + down) + right) * f16vec4(0.0902099609375hf);
    f16vec4 diagonals = (((down_left + up_left) + up_right) + down_right) * f16vec4(0.07708740234375hf);
    f16vec4 far_axes = (((far_up + far_left) + far_down) + far_right) * f16vec4(0.05633544921875hf);
    return ((near_axes + centre) + diagonals) + far_axes;
}

//@re D QuartzCore _Z29variable_blur_downsample_baseILb1EEDv4_Dh20VertexDownBlurOutputN5metal9texture2dIDhLNS2_6accessE0ELNS2_16memory_coherenceE0EvEENS2_7samplerERU11MTLconstantK30VariableBlurDownsampleUniformsRU11MTLconstantKDh
f16vec4 variable_blur_clamp_downsample_frag_lph(vec2 texcoord0)
{
    const float dx = u.texel_x;
    const float dy = u.texel_y;
    const vec2 lo = u.clamp_rect.xy;
    const vec2 hi = u.clamp_rect.zw;
    f16vec4 far_left = f16vec4(texture(texture0, clamp(vec2(dx * -kFar, 0.0) + texcoord0, lo, hi)));
    f16vec4 up_left = f16vec4(texture(texture0, clamp(vec2(dx * -kNear, dy * -kNear) + texcoord0, lo, hi)));
    f16vec4 left = f16vec4(texture(texture0, clamp(vec2(dx * -kNear, 0.0) + texcoord0, lo, hi)));
    f16vec4 down_left = f16vec4(texture(texture0, clamp(vec2(dx * -kNear, dy * kNear) + texcoord0, lo, hi)));
    f16vec4 far_up = f16vec4(texture(texture0, clamp(vec2(0.0, dy * -kFar) + texcoord0, lo, hi)));
    f16vec4 up = f16vec4(texture(texture0, clamp(vec2(0.0, dy * -kNear) + texcoord0, lo, hi)));
    f16vec4 centre = f16vec4(texture(texture0, clamp(texcoord0, lo, hi))) * f16vec4(0.10546875hf);
    f16vec4 down = f16vec4(texture(texture0, clamp(vec2(0.0, dy * kNear) + texcoord0, lo, hi)));
    f16vec4 far_down = f16vec4(texture(texture0, clamp(vec2(0.0, dy * kFar) + texcoord0, lo, hi)));
    f16vec4 up_right = f16vec4(texture(texture0, clamp(vec2(dx * kNear, dy * -kNear) + texcoord0, lo, hi)));
    f16vec4 right = f16vec4(texture(texture0, clamp(vec2(dx * kNear, 0.0) + texcoord0, lo, hi)));
    f16vec4 down_right = f16vec4(texture(texture0, clamp(vec2(dx * kNear, dy * kNear) + texcoord0, lo, hi)));
    f16vec4 far_right = f16vec4(texture(texture0, clamp(vec2(dx * kFar, 0.0) + texcoord0, lo, hi)));
    f16vec4 near_axes = (((up + left) + down) + right) * f16vec4(0.0902099609375hf);
    f16vec4 diagonals = (((down_left + up_left) + up_right) + down_right) * f16vec4(0.07708740234375hf);
    f16vec4 far_axes = (((far_up + far_left) + far_down) + far_right) * f16vec4(0.05633544921875hf);
    return ((near_axes + centre) + diagonals) + far_axes;
}

#endif
