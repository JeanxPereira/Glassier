// fixed_frag_lph_cph (default.metallib on 26B131, QuartzCore.default_mod237) as the layer graph draws it
// (Glassier-Evidence Notes/QuartzCore/UberFragment26B131.md): the texture functions 0, 1, 3, 5, 6, 7, 10 and 15 over up to
// two images, the colour matrices 18 to 22 over one and the vibrant one, 53, each image the sample (image function 0), the sample with alpha 1 (1),
// a coverage function (9 square, 10 circle, 11..13 the supercircles, 14 a rounded rectangle under a Gaussian) of its texcoord or the destination (42), the coordinate function 0, the filter of one sample_texture_2d, no premultiply, no
// colour opcodes, no noise, no EDR or HDR stage, and the fragment blends 0..36, 42, 43, 53..57, 61 and 63. Every function constant is a
// specialization constant; the host (Render/Uber.cpp) refuses any value not listed here before a pipeline is made.
//
// The includer opens the file with `#version 450` and the extensions GlassHalf.glsl names, and defines UBER_FIXED_DEST
// when the draw reads the destination (texture function 15, or a blend the pipeline does not lift).

#ifndef UBER_FIXED_GLSL
#define UBER_FIXED_GLSL

#include "GlassHalf.glsl"
#include "UberPlus.glsl"
#include "UberBlendModes.glsl"
#include "UberVibrantMatrix.glsl"

layout(constant_id = 28) const uint fc_texture_function = 1u;
layout(constant_id = 29) const uint fc_blend_function = 63u;
layout(constant_id = 32) const uint fc_image_count = 1u;
layout(constant_id = 47) const uint fc_image_function0 = 0u;
layout(constant_id = 48) const uint fc_image_function1 = 0u;

// CA::OGL::Metal::Uniform (272 bytes): image_arg at 0, three float4 per image; image 0's supercircle parameters are
// image_arg[0], image 1's image_arg[3] (encode_uniform_image_arg, flag 0x10 of image functions 11..13). The blend's arguments
// are the second member (offset 96, six half4: the matrix's five columns, then clamp and preserve_hue), which blend 42 reads.
// The function's union (offset 208, eight half4: encode_uniform_function_args) holds the colour matrices 18 to 22's halves.
layout(std430, binding = 33) readonly buffer UberFixedUniforms
{
    layout(offset = 0) vec4 image_arg[6];
    layout(offset = 96) f16vec4 blend_args[6];
    layout(offset = 208) f16vec4 function_arg[8];
} uber_fixed_uniforms;

layout(std430, binding = 34) readonly buffer UberFixedLodBias
{
    float uber_fixed_lod_bias;
};

layout(binding = 67) uniform texture2D img_tex_0A;
layout(binding = 192) uniform sampler img_samp_0;
layout(binding = 68) uniform texture2D img_tex_1A;
layout(binding = 193) uniform sampler img_samp_1;

// `half 1.000170e-04`: the smallest width of square_image.
const float16_t kUberHalfEpsilon = 1.000170e-04hf;
// `float 0x38D1B717`: the smallest width of the float coverage functions.
const float kUberFloatEpsilon = 9.99999974737875163555e-05;
// `f0x3FC3AB4B`, `-5.286650e-01`: the continuous corner's reach (1.52866495) and its offset.
const float kReach = 1.52866495;
const float kReachOffset = -5.286650e-01;

//@re D QuartzCore _ZN10UberShaderIDhDhE12square_imageEDv2_Dh
float16_t square_image(f16vec2 c)
{
    f16vec2 w = f16vec2(fwidthFine(vec2(c)));                          // %2 (32-bit derivatives, narrowed)
    f16vec2 m = max(w, f16vec2(kUberHalfEpsilon));                     // %3
    f16vec2 s = clamp((1.0hf - abs(c)) / m + 0.5hf, 0.0hf, 1.0hf);     // %5..%8
    return s.x * s.y;                                                  // %11
}

//@re D QuartzCore _ZN10UberShaderIDhDhE12circle_imageEDv2_f
float16_t circle_image(vec2 c)
{
    float r = sqrt(dot(c, c));                                         // %3
    float w = max(fwidthFine(r), kUberFloatEpsilon);                   // %4, %5
    return float16_t(clamp((1.0 - r) / w + 0.5, 0.0, 1.0));            // %6..%9
}

// The continuous corner's second distance (d2 of the three supercircles): the reach-scaled point's length past the corner.
//@own: the d2 term the three supercircle functions repeat inline
float supercircle_reach_length(vec2 a)
{
    return length(max(vec2(0.0), a * kReach + kReachOffset));
}

//@re D QuartzCore _ZN10UberShaderIDhDhE17supercircle_imageEDv2_fDv4_f
float16_t supercircle_image(vec2 c, vec4 p)
{
    vec2 a = abs(c);
    float r = sqrt(dot(a, a));
    float hi = max(a.x, a.y);
    float t = hi == 0.0 ? 0.0 : clamp(min(a.x, a.y) / hi, 0.0, 1.0);
    float q = ((((3.156010e+00 - t * 9.260540e-01) * t + -3.641220e+00) * t + 1.268030e+00) * t + 2.685310e-01);   // %14..%21
    float d1 = (r + 1.0) + (-1.0 / (1.0 - t * t * q));                 // %23, %27
    float d2 = supercircle_reach_length(a) * 0.654165566 + 0.345834434;    // %29..%34
    float k = a.y > a.x ? p.x : p.y;
    float v = float(float16_t(mix_air(d1, d2, k) - 1.0));              // %40, %42
    float w = max(fwidthFine(v + 1.0), kUberFloatEpsilon);             // %44, %45
    return float16_t(clamp(0.5 - v / w, 0.0, 1.0));                    // %48
}

//@re D QuartzCore _ZN10UberShaderIDhDhE21supercircle_id0_imageEDv2_fDv4_f
float16_t supercircle_id0_image(vec2 c, vec4 p)
{
    vec2 a = abs(c);
    vec2 b = max(vec2(0.0), a * 1.32927394 + -0.329273939);
    float r = length(b);
    float u = clamp(1.0 - abs(b.y - b.x), 0.0, 1.0);
    float q = ((((-1.5 - u * 1.130000e+00) * u + 1.215000e+01) * u + -1.740000e+01) * u + 9.0) * u + -1.200000e-01;   // %17..%26
    float d1 = r - u * 0.0540278479 * q;                                // %29
    float d2 = (supercircle_reach_length(a) - 1.0) * 0.869565248 + 1.0; // %37
    float k = a.y > a.x ? p.x : p.y;
    float v = mix_air(d1, d2, k);
    // The gate and the ramp read v after a fwidth every lane computes: the derivative is taken before the branch.
    float w = max(fwidthFine(v), kUberFloatEpsilon);
    return v < 0.8 ? 1.0hf : float16_t(clamp((1.0 - v) / w + 0.5, 0.0, 1.0));
}

//@re D QuartzCore _ZN10UberShaderIDhDhE21supercircle_id1_imageEDv2_fDv4_f
float16_t supercircle_id1_image(vec2 c, vec4 p)
{
    vec2 a = abs(c);
    vec2 b = max(vec2(0.0), a * 1.2738874 + -0.273887396);
    float r = length(b);
    float hi = max(b.x, b.y);
    float t = hi == 0.0 ? 0.0 : min(b.x, b.y) / hi;
    float q = (((1.603350e+01 - t * 4.821470e+00) * t + -1.785800e+01) * t + 4.901320e+00) * t + 2.744640e+00;   // %18..%25
    float d1 = r - t * t * 6.903560e-02 * q;                           // %29
    float d2 = (supercircle_reach_length(a) - 1.0) * 0.833333313 + 1.0; // %37
    float k = a.y > a.x ? p.x : p.y;
    float v = mix_air(d1, d2, k);
    float w = max(fwidthFine(v), kUberFloatEpsilon);
    return v < 0.8 ? 1.0hf : float16_t(clamp((1.0 - v) / w + 0.5, 0.0, 1.0));
}

// A rounded rectangle under a Gaussian: `c` from the corner's inner point in units of its reach, the fit's numbers in `p` and `q`.
//@re D QuartzCore _ZN10UberShaderIDhDhE17rr_gaussian_imageEDv2_f
float16_t rr_gaussian_image(vec2 c, vec4 p, vec4 q)
{
    float r = sqrt(dot(c, c));
    float t = clamp(min(c.x, c.y) / max(c.x, c.y), 0.0, 1.0);
    float s = (((p.x * t + p.y) * t + p.z) * t + p.w) * t + q.x;
    float d = (r - 1.0) - r * t * t * s;
    float x = d * (q.y + (3.0 - 2.0 * t) * t * t * q.z);
    float16_t y = clamp(float16_t(x * 0.25 + 0.5), 0.0hf, 1.0hf) * 4.0hf - 2.0hf;
    float16_t z = y * y;
    return 0.5hf + y * (-0.560546875hf + z * (1.682130e-01hf + z * (-0.034454345703125hf + z * 0.0029544830322265625hf)));
}

// One image: the sample (function 0), the sample with alpha 1 (1) or a coverage function splatted to four channels (%48).
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_fixed_image(uint function, vec2 t, vec4 arg, vec4 more, texture2D tex, sampler samp, f16vec4 d)
{
    if (function == 42u) return d;                                    // label 759: the destination value D (%341)
    if (function == 0u) return f16vec4(texture(sampler2D(tex, samp), t, uber_fixed_lod_bias));
    if (function == 1u) return f16vec4(f16vec3(texture(sampler2D(tex, samp), t, uber_fixed_lod_bias).rgb), 1.0hf);
    if (function == 9u) return f16vec4(square_image(f16vec2(t)));
    if (function == 10u) return f16vec4(circle_image(t));
    if (function == 11u) return f16vec4(supercircle_image(t, arg));
    if (function == 12u) return f16vec4(supercircle_id0_image(t, arg));
    if (function == 14u) return f16vec4(rr_gaussian_image(t, arg, more));
    if (function == 25u) return f16vec4(texture(sampler2D(tex, samp), t, uber_fixed_lod_bias).a);   // labels 693 and 1215: .wwww, the A8 formats
    return f16vec4(supercircle_id1_image(t, arg));
}

// The half `k` of the union (function_arg's lanes in order).
//@own: the union's half k, whatever the half4 it sits in
float16_t uber_fixed_arg(uint k)
{
    return uber_fixed_uniforms.function_arg[k >> 2][k & 3u];
}

// The colour matrices 18 to 22 over the premultiplied image value I and the vertex colour C (FilterApply26B131.md section 6.1;
// the columns are the five half4 of the union, input R, G, B, A, then the offsets).
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_fixed_color_matrix(uint function, f16vec4 i, f16vec4 c)
{
    const f16vec4 col0 = uber_fixed_uniforms.function_arg[0], col1 = uber_fixed_uniforms.function_arg[1];
    const f16vec4 col2 = uber_fixed_uniforms.function_arg[2], col3 = uber_fixed_uniforms.function_arg[3];
    const f16vec4 col4 = uber_fixed_uniforms.function_arg[4];
    if (function == 21u) {                                             // color_matrix_4x4_bias, line 8049
        const float16_t a = max(i.w, kUberHalfEpsilon);
        const f16vec3 u = i.rgb / f16vec3(a);
        const f16vec4 o = ((col0 * u.r + col1 * u.g) + col2 * u.b + col3 * i.w) + col4;
        const float16_t alpha = saturate_half(o.w);
        return f16vec4(o.rgb * f16vec3(alpha), alpha);
    }
    if (function == 22u) {                                             // color_matrix_4x4_bias_premultiplied, line 8020
        const f16vec4 o = ((col0 * i.r + col1 * i.g) + col2 * i.b + col3 * i.w) + col4;
        return f16vec4(o.rgb, saturate_half(o.w));
    }
    // 18, 19 and 20: the 3 x 3 columns (h0..h8), the bias h9..h11 scaled by the input alpha, then C.a on all four lanes.
    const f16vec3 c0 = f16vec3(uber_fixed_arg(0u), uber_fixed_arg(1u), uber_fixed_arg(2u));
    const f16vec3 c1 = f16vec3(uber_fixed_arg(3u), uber_fixed_arg(4u), uber_fixed_arg(5u));
    const f16vec3 c2 = f16vec3(uber_fixed_arg(6u), uber_fixed_arg(7u), uber_fixed_arg(8u));
    f16vec3 rgb = (c0 * i.r + c1 * i.g) + c2 * i.b;
    if (function != 18u) rgb += f16vec3(uber_fixed_arg(9u), uber_fixed_arg(10u), uber_fixed_arg(11u)) * i.w;
    f16vec4 o = f16vec4(rgb, i.w);
    if (function == 20u) o *= f16vec4(c.w);
    return o;
}

// The texture function (%98) of I0, I1, the vertex colour C and the destination D.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_fixed_texture_function(f16vec4 i0, f16vec4 i1, f16vec4 c, f16vec4 d)
{
    if (fc_texture_function == 0u) return c;
    if (fc_texture_function == 1u) return i0;
    if (fc_texture_function == 3u) return c * i0;
    if (fc_texture_function == 5u) return c * i0 * i1.w;
    if (fc_texture_function == 6u) return c * i0 * (1.0hf - i1.w);
    if (fc_texture_function == 7u) return mix_air(i1, i0, f16vec4(c.w));
    if (fc_texture_function == 10u) return i1 + i0;
    if (fc_texture_function == 11u) return c * i0.w;                  // a silhouette shadow: the colour by the blurred alpha
    if (fc_texture_function >= 18u && fc_texture_function <= 22u) return uber_fixed_color_matrix(fc_texture_function, i0, c);
    if (fc_texture_function == 53u)                                    // the destination through the matrix, by the image's alpha
        return vibrant_color_matrix(i0, d, uber_fixed_uniforms.function_arg[0], uber_fixed_uniforms.function_arg[1],
                                    uber_fixed_uniforms.function_arg[2], uber_fixed_uniforms.function_arg[3],
                                    uber_fixed_uniforms.function_arg[4], uber_fixed_uniforms.function_arg[5].x,
                                    uber_fixed_uniforms.function_arg[5].y);
    return mix_air(i1, d, f16vec4(i0.w));   // 15
}

// clearIconBlendMode: the source's channels are weights over the destination, not a colour. Red lays the destination lightened over
// itself, green adds to the alpha (what passes 1 taken off the colour, so a darkening), blue lays the result lightened for the highlights.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_fixed_clear_icon(f16vec4 s, f16vec4 d)
{
    const f16vec4 light = f16vec4(d.r * f16vec3(1.91504hf, -0.0850220hf, -0.0850220hf) + d.g * f16vec3(-0.285889hf, 1.71387hf, -0.285889hf) +
                                  d.b * f16vec3(-0.0290070hf, -0.0290070hf, 1.970703125hf) + 0.89990234375hf, d.w);
    f16vec4 t = s.r * light;
    t.rgb = clamp(t.rgb, f16vec3(-0.75hf * t.w), f16vec3(float16_t(1.0864 * float(t.w))));
    const f16vec4 x = t + (1.0hf - t.w) * d;
    const float16_t sum = x.w + s.g, a = saturate_half(sum);
    const f16vec4 z = f16vec4(x.rgb + (a - sum), a);
    f16vec4 y = s.b * f16vec4(z.r * f16vec3(1.34668hf, -0.053009033203125hf, -0.053009033203125hf) + z.g * f16vec3(-0.178955078125hf, 1.220703125hf, -0.178955078125hf) +
                              z.b * f16vec3(-0.0180054hf, -0.0180054hf, 1.38184hf) + 0.199951171875hf, z.w);
    y.rgb = clamp(y.rgb, f16vec3(-0.75hf * y.w), f16vec3(float16_t(1.0864 * float(y.w))));
    return y + (1.0hf - y.w) * z;
}

// The fragment blend (%100) of the source S over the destination D: 0..28, 42 (which reads the backdrop B, the second
// attachment) and 63.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_fixed_blend(f16vec4 s, f16vec4 d, f16vec4 backdrop)
{
    const uint b = fc_blend_function;
    if (b == 63u) return s;
    if (b == 42u)
        return backdrop_aware_vibrant_color_matrix_sover(
            s, backdrop, d, uber_fixed_uniforms.blend_args[0], uber_fixed_uniforms.blend_args[1], uber_fixed_uniforms.blend_args[2],
            uber_fixed_uniforms.blend_args[3], uber_fixed_uniforms.blend_args[4], uber_fixed_uniforms.blend_args[5].x,
            uber_fixed_uniforms.blend_args[5].y);
    if (b == 43u) {   // vibrant_color_matrix_sover: the destination through the matrix, what blend 42 becomes on the window's own target
        f16vec4 o = vibrant_color_matrix(s, d, uber_fixed_uniforms.blend_args[0], uber_fixed_uniforms.blend_args[1], uber_fixed_uniforms.blend_args[2],
                                         uber_fixed_uniforms.blend_args[3], uber_fixed_uniforms.blend_args[4], uber_fixed_uniforms.blend_args[5].x,
                                         uber_fixed_uniforms.blend_args[5].y);
        return f16vec4(1.0hf - o.a) * d + o;
    }
    if (b == 0u) return f16vec4(0.0hf);
    if (b == 1u) return s;
    if (b == 2u) return d;
    if (b == 3u) return s + d * (1.0hf - s.w);
    if (b == 4u) return s * d.w;
    if (b == 5u) return s * (1.0hf - d.w);
    if (b == 6u) return s * d.w + d * (1.0hf - s.w);
    if (b == 7u) return s * (1.0hf - d.w) + d;
    if (b == 8u) return s.w * d;
    if (b == 9u) return (1.0hf - s.w) * d;
    if (b == 10u) return s * (1.0hf - d.w) + s.w * d;
    if (b == 11u) return s * (1.0hf - d.w) + (1.0hf - s.w) * d;
    if (b == 12u) return s + d;
    if (b == 13u) return d - s;
    if (b == 14u) return s - d;
    if (b == 15u) return s * d;
    if (b == 16u) return (1.0hf - s) * d + s;
    if (b == 17u) return min(s, d);
    if (b == 18u) return max(s, d);
    if (b == 19u) return f16vec4(s.rgb + d.rgb, s.w + (1.0hf - s.w) * d.w);
    if (b == 20u) return f16vec4(s.rgb + d.rgb - 2.0hf * s.rgb * d.rgb, s.w + (1.0hf - s.w) * d.w);
    if (b == 21u) return f16vec4(mix_air(d.rgb, s.rgb, f16vec3(d.w)), 1.0hf);
    if (b == 22u) return f16vec4(s.rgb, 0.0hf) + d;
    if (b == 23u) return d - f16vec4(s.rgb, 0.0hf);
    if (b == 24u) return f16vec4(d.rgb, s.w);
    if (b == 25u) return f16vec4(d.rgb, s.w * d.w);
    if (b == 26u) return uber_plus_darker(s, d);
    if (b == 27u) return f16vec4(s.rgb + d.rgb - s.w, d.w);
    if (b == 61u) return uber_plus_lighter(s, d);
    if ((b >= 29u && b <= 36u) || (b >= 54u && b <= 57u)) return uber_generic_blend(b, s, d);
    if (b == 53u) return uber_fixed_clear_icon(s, d);
    return s * (1.0hf - d.w) + ((1.0hf - s.w) + s) * d;   // 28
}

// The whole function: images, texture function, blend, the alpha saturated after the blend.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_fixed(vec2 t0, vec2 t1, f16vec4 c, f16vec4 d, f16vec4 backdrop)
{
    f16vec4 i0 = f16vec4(0.0hf), i1 = f16vec4(0.0hf);
    if (fc_image_count >= 1u) i0 = uber_fixed_image(fc_image_function0, t0, uber_fixed_uniforms.image_arg[0], uber_fixed_uniforms.image_arg[1], img_tex_0A, img_samp_0, d);
    if (fc_image_count >= 2u) i1 = uber_fixed_image(fc_image_function1, t1, uber_fixed_uniforms.image_arg[3], uber_fixed_uniforms.image_arg[4], img_tex_1A, img_samp_1, d);
    f16vec4 r = uber_fixed_blend(uber_fixed_texture_function(i0, i1, c, d), d, backdrop);
    r.w = saturate_half(r.w);
    if (fc_blend_function == 32u || fc_blend_function == 33u) r.rgb = min(r.rgb, f16vec3(r.w));
    return r;
}

#endif
