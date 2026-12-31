// The generic path of the uber fragment function's blends (fixed_frag_lph_cph, QuartzCore.default_mod237 on 26B131; UberFragment26B131.md
// "Fragment blend"): source over, with what the two share given by the blend.

#ifndef UBER_BLEND_MODES_GLSL
#define UBER_BLEND_MODES_GLSL

#include "GlassHalf.glsl"

const f16vec3 kBlendLuminance = f16vec3(0.300048828125hf, 0.58984375hf, 0.10998535156250hf);

//@re D QuartzCore _ZN10UberShaderIDhDhE3satEDv3_Dh
float16_t blend_saturation(f16vec3 c)
{
    return max(max(c.r, c.g), c.b) - min(min(c.r, c.g), c.b);
}

// Moved to a luminance, then drawn towards it by the end that left 0 to 1: the lower one of a darkened colour, the upper of a lightened one.
//@re D QuartzCore _ZN10UberShaderIDhDhE7set_lumEDv3_DhDh
f16vec3 blend_with_luminance(f16vec3 c, float16_t luminance)
{
    const float16_t moved = luminance - dot(c, kBlendLuminance);
    const f16vec3 x = c + f16vec3(moved);
    const float16_t l = dot(x, kBlendLuminance);
    const float16_t high = max(max(x.r, x.g), x.b), low = min(min(x.r, x.g), x.b);
    if (!(high > 1.0hf || low < 0.0hf)) return x;
    const float16_t k = moved < 0.0hf ? l / max(l - low, kEpsilon) : (1.0hf - l) / max(high - l, kEpsilon);
    return k * (x - l) + l;
}

// The greatest channel at `s`, the least at 0, the one between in proportion.
//@re D QuartzCore _ZN10UberShaderIDhDhE7set_satEDv3_DhDh
f16vec3 blend_with_saturation(f16vec3 c, float16_t s)
{
    const float16_t high = max(max(c.r, c.g), c.b), low = min(min(c.r, c.g), c.b);
    if (!(high > low)) return f16vec3(0.0hf);
    return (c - low) * s / (high - low);
}

//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_generic_blend(uint b, f16vec4 s, f16vec4 d)
{
    const f16vec3 over = (1.0hf - s.w) * d.rgb + s.rgb * (1.0hf - d.w);
    const float16_t both = s.w * d.w;
    f16vec3 f;
    if (b == 29u) f = mix(2.0hf * d.rgb * s.rgb, 2.0hf * (s.rgb * d.w + (s.w - s.rgb) * d.rgb) - both, greaterThanEqual(d.rgb, f16vec3(d.w * 0.5hf)));   // overlay
    else if (b == 30u) f = min(s.w * d.rgb, s.rgb * d.w);                                                                                               // darken
    else if (b == 31u) f = max(s.w * d.rgb, s.rgb * d.w);                                                                                               // lighten
    else if (b == 32u) f = min(f16vec3(s.w), s.w * s.w * d.rgb / max(s.w - s.rgb, f16vec3(kEpsilon)));                                                  // color dodge
    else if (b == 33u) f = mix(f16vec3(0.0hf), both - s.w * s.w * (d.w - d.rgb) / max(s.rgb, f16vec3(kEpsilon)), greaterThanEqual(s.rgb, f16vec3(kEpsilon)));   // color burn
    else if (b == 34u) f = 2.0hf * s.rgb * d.rgb - (2.0hf * s.rgb - s.w) * d.rgb * d.rgb / max(d.w, kEpsilon);                                          // soft light
    else if (b == 35u) f = mix(2.0hf * d.rgb * s.rgb, both - 2.0hf * (d.w - d.rgb) * (s.w - s.rgb), greaterThanEqual(s.rgb, f16vec3(s.w * 0.5hf)));     // hard light
    else if (b == 36u) f = abs(s.w * d.rgb - s.rgb * d.w);                                                                                              // difference
    else {
        const f16vec3 x = s.rgb / max(s.w, kEpsilon), y = d.rgb / max(d.w, kEpsilon);
        const float16_t below = dot(y, kBlendLuminance);
        if (b == 54u) f = blend_with_luminance(blend_with_saturation(x, blend_saturation(y)), below);        // hue
        else if (b == 55u) f = blend_with_luminance(blend_with_saturation(y, blend_saturation(x)), below);   // saturation
        else if (b == 56u) f = blend_with_luminance(x, below);                                               // color
        else f = blend_with_luminance(y, dot(x, kBlendLuminance));                                           // luminosity
        f *= both;
    }
    return f16vec4(over + f, s.w + d.w - both);
}

#endif
