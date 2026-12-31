// Two blend functions of the uber fragment function (fixed_frag_lph_cph, QuartzCore.default_mod237 on 26B131) that read the destination
// whatever draws: 26 plusDarker and 61, plusLighter with its clamp (UberFragment26B131.md).

#ifndef UBER_PLUS_GLSL
#define UBER_PLUS_GLSL

#include "GlassHalf.glsl"

//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_plus_darker(f16vec4 s, f16vec4 d)
{
    float16_t a = min(1.0hf, s.w + d.w);
    return f16vec4(s.rgb + d.rgb + (a - (s.w + d.w)), a);
}

// The sum, its colour no brighter than the destination's lightest + 0.159.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_plus_lighter(f16vec4 s, f16vec4 d)
{
    const f16vec4 sum = s + d;
    const float16_t a = max(max(max(d.r, d.g), d.b) + 0.159058hf, 1.15918hf);
    return f16vec4(min(sum.rgb, f16vec3(a)), sum.w);
}

#endif
