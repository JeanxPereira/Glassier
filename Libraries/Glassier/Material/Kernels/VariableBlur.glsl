// variable_blur_frag_lph (default.metallib on 26B131, QuartzCore.default_mod177), texture function 41: the blur of
// Context::variable_blur_surface. A pixel's radius is the uniform's times the mask's alpha (texture(4), at texcoord1), or its red with a blur
// fill, whose opacities the mask's green scales: the darker, the lighter and the plain mix of the colour with a wider blur; the source
// (texture(3), the pyramid of create_variable_blur_mip_surface) is read at the four corners of a square at the level that radius
// names, divided by its alpha under the edge modes, and faded. The includer opens the file with #version 450 and its extension
// lines (GlassHalf.glsl).
//
// Not carried, and refused by the draw: the dither (uniform 1, with texture(9) and buffer(5)) and the high quality's bicubic read
// (uniform 12).
#ifndef VARIABLE_BLUR_GLSL
#define VARIABLE_BLUR_GLSL

#include "GlassHalf.glsl"

// VariableBlurUniforms by the IR's float indices; the names are by role.
layout(std430, binding = 33) readonly buffer VariableBlurUniforms
{
    layout(offset = 0)  float radius;       // 0
    layout(offset = 8)  float edge_mode;    // 2: 1 divides by the result's own alpha, 2 by that of the pixel edge_offset below
    layout(offset = 12) float edge_offset;  // 3
    layout(offset = 16) vec2 texel;         // 4, 5: the taps' step per level
    layout(offset = 24) float fade_scale;   // 6
    layout(offset = 28) float fade_bias;    // 7
    layout(offset = 32) float fill_radius;  // 8
    layout(offset = 36) float fill_darken;  // 9
    layout(offset = 40) float fill_lighten; // 10
    layout(offset = 44) float fill_normal;  // 11
} u;

layout(std430, binding = 38) readonly buffer EdrScale
{
    float16_t edr_scale;
};

layout(binding = 67) uniform sampler2D source_texture;
layout(binding = 68) uniform sampler2D mask_texture;

// VariableBlurQuality 2: the four corners, (+, +), (+, -), (-, +), (-, -) in the order the IR adds them.
//@re D QuartzCore _Z27sample_variable_blur_mipmapN5metal9texture2dIDhLNS_6accessE0ELNS_16memory_coherenceE0EvEEDv2_fDv2_DhDhb19VariableBlurQuality
f16vec4 sample_variable_blur_mipmap(vec2 centre, f16vec2 texel, float16_t radius)
{
    const float16_t lod = blur_lod(radius);
    const vec2 reach = vec2(f16vec2(lod) * texel);
    const f16vec4 a = sample_half4_level(source_texture, centre + reach, lod);
    const f16vec4 b = sample_half4_level(source_texture, centre + vec2(reach.x, -reach.y), lod);
    const f16vec4 c = sample_half4_level(source_texture, centre + vec2(-reach.x, reach.y), lod);
    const f16vec4 d = sample_half4_level(source_texture, centre - reach, lod);
    const f16vec4 mean = (((b + a) + c) + d) * 0.25hf;
    return f16vec4(flush_to_zero(mean.xyz), mean.w);
}

// VariableBlurQuality 1, divided by its alpha: two corners, (+, +) and (-, -).
//@re D QuartzCore _Z27sample_variable_blur_mipmapN5metal9texture2dIDhLNS_6accessE0ELNS_16memory_coherenceE0EvEEDv2_fDv2_DhDhb19VariableBlurQuality
f16vec3 sample_variable_blur_fill(vec2 centre, f16vec2 texel, float16_t radius)
{
    const float16_t lod = blur_lod(radius);
    const vec2 reach = vec2(f16vec2(lod) * texel);
    const f16vec4 mean = (sample_half4_level(source_texture, centre - reach, lod) + sample_half4_level(source_texture, centre + reach, lod)) * 0.5hf;
    return flush_to_zero(mean.xyz / max(mean.w, 0.00010001659393310547hf));
}

//@re D QuartzCore variable_blur_frag_lph
f16vec4 variable_blur_frag_lph(vec2 texcoord0, vec2 texcoord1)
{
    const bool fill = u.fill_darken > 0.0 || u.fill_lighten > 0.0 || u.fill_normal > 0.0;
    const f16vec4 mask = sample_half4(mask_texture, texcoord1);
    const float16_t amount = saturate_half(fill ? mask.x : mask.w), filled = saturate_half(fill ? mask.y : mask.w);
    const float16_t radius = float16_t(u.radius * float(amount));
    const f16vec2 texel = f16vec2(u.texel);
    f16vec4 colour = sample_variable_blur_mipmap(texcoord0, texel, radius);
    if (u.edge_mode == 2.0) {
        const float16_t alpha = sample_variable_blur_mipmap(vec2(texcoord0.x, u.edge_offset + texcoord0.y), texel, radius).w;
        colour = f16vec4(1.0hf / max(0.0010004043579101562hf, alpha)) * colour;
    } else if (u.edge_mode == 1.0) {
        colour = f16vec4(f16vec3(1.0hf / max(0.0010004043579101562hf, colour.w)) * colour.xyz, 1.0hf);
    }
    if (fill) {
        const f16vec3 wide = sample_variable_blur_fill(texcoord0, texel, float16_t(u.fill_radius));
        const f16vec3 own = colour.xyz / max(colour.w, 0.00010001659393310547hf);
        const float16_t darken = float16_t(u.fill_darken * float(filled)), lighten = float16_t(u.fill_lighten * float(filled));
        const f16vec3 toned = min(own, wide) * darken + max(own, wide) * lighten + own * (1.0hf - (darken + lighten));
        colour.xyz = mix(toned, wide, f16vec3(float16_t(u.fill_normal * float(filled)))) * colour.w;
    }
    const float16_t fade = float16_t(clamp(u.fade_scale * float(radius) + u.fade_bias, 0.0, 1.0));
    const f16vec4 faded = f16vec4(fade) * colour;
    return f16vec4(faded.xyz * f16vec3(edr_scale), faded.w);
}

#endif
