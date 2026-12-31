// The SDF effects of the uber fragment function that draw the key/fill highlight, and the instance of fixed_frag_lph_cph
// (default.metallib on 26B131, QuartzCore.default_mod237) that runs them: texture function 67 (`sdf_key_fill_highlight`) or
// 68 (`sdf_diffuse_kf_highlight`), one image, image function 0 (the image is a sample of `img_tex_0A`), coordinate function 0
// (the interpolated texture coordinate itself), filter 0 (one air.sample_texture_2d with the lod bias), no colour program,
// blend function 63 (none), destination function 0, no premultiply, no noise, no EDR or HDR stage, vertex layout 0, no
// perspective. With those constants the function is: image 0 = sample(img_tex_0A, texcoord0A_lin, bias lod_bias), the
// effect of image 0 and the half4s of the Uniform's union, written to color(0). Image function 20, 21 or 22 (the analytic
// field of an SDF layer whose one element is inlined and drawn through emit_sdf_bounds, no surface bound) computes image 0
// from the texture coordinate and the Uniform's first float4s instead (rect_sdf_image, supercircle_sdf_image<false>,
// supercircle_sdf_image<true>). The function's other image functions and stages are not ported.
//
// The image's four channels are the field the effect reads: x the signed distance (negative inside), yz its gradient.
//
// Bindings (Metal's indices): `uniforms` (CA::OGL::Metal::Uniform, 272 bytes) fragment buffer(1) (33), its first six float4s
// the images' arguments (encode_uniform_image_arg: for 20 the field's arg and tr, for 21 and 22 arg, tr and arg2, the
// SdfFragmentUniforms emit_sdf_bounds wrote), its union at 208 the effect's arguments; `lod_bias` buffer(2) (34);
// `img_tex_0A` texture(3) (67); `img_samp_0` sampler(0) (192).
// The specialization constant 28 is the function constant fc_texture_function (MTL_FC_INIT_28): 63 (`sdf_shadow`), 64
// (`sdf_shadow_punchout`), 65 (`sdf_glass_highlight`), 67 or 68; 47 is
// fc_image_function0 (MTL_FC_INIT_47): 0, 20, 21 or 22.
//
// The includer opens the file with `#version 450` and the extensions GlassHalf.glsl names.

#ifndef UBER_SDF_EFFECT_GLSL
#define UBER_SDF_EFFECT_GLSL

#include "GlassHalf.glsl"
#include "GlassSdf.glsl"

layout(constant_id = 28) const uint fc_texture_function = 67u;
layout(constant_id = 47) const uint fc_image_function0 = 0u;
layout(constant_id = 29) const uint fc_blend_function = 63u;

// The Uniform's union (offset 208): texture function 67 reads four half4 arguments and two colours (208..248), 68 five and
// two colours (208..256). Its second member (offset 96, six half4) holds encode_uniform_blend_arg's halves.
layout(std430, binding = 33) readonly buffer UberUniform
{
    layout(offset = 0) vec4 image_args[6];
    layout(offset = 96) f16vec4 blend_args[6];
    layout(offset = 208) f16vec4 function_args[8];
} uber_uniforms;

// An includer that defines UBER_SDF_EFFECT_ANALYTIC draws the analytic fields alone (image function 20, 21 or 22): the
// sampled image and its lod bias, which those functions never read, are left out of its interface.
#ifndef UBER_SDF_EFFECT_ANALYTIC
layout(std430, binding = 34) readonly buffer UberLodBias
{
    float uber_lod_bias;
};

layout(binding = 67) uniform texture2D img_tex_0A;
layout(binding = 192) uniform sampler img_samp_0;
#endif

// The coverage of the band 0 .. `limit` of the distance `d` (float), antialiased by `width`: not a function of the metallib,
// the run the IR repeats inline for each lobe (%37..%53 of sdf_key_fill_highlight). `stepped` mixes the band between its
// step and its ramp by `weight`; the diffuse lobes of sdf_diffuse_kf_highlight take the ramp alone (%95..%108).
//@own: the band of a highlight lobe, inlined at each use in the IR
float sdf_lobe_band(float d, float limit, float weight, float width, bool stepped)
{
    float t = clamp(d / limit, 0.0, 1.0);                                  // air.fast_saturate.f32
    float ramp = 1.0 - t;
    float band = stepped ? mix_air(t < 1.0 ? 1.0 : 0.0, ramp, weight) : ramp;
    float inner = clamp(d / width + 0.5, 0.0, 1.0);
    float outer = clamp((limit - d) / width + 0.5, 0.0, 1.0);
    return (inner * band) * outer;
}

// The lobe's angular weight, in half: saturate((dot - a) / max(1 - a, epsilon)) (%54..%58 of sdf_key_fill_highlight).
//@own: the angular weight of a highlight lobe, inlined at each use in the IR
float16_t sdf_lobe_angle(float16_t dotted, float16_t a)
{
    return saturate_half((dotted - a) / max(1.0hf - a, kEpsilon));        // air.fmax.f16, air.saturate.f16
}

// `float 0x38D1B717`: the smallest edge width, 1e-4 as a float.
const float kSdfEdgeWidthFloor = 9.99999974737875163555e-05;

//@re D QuartzCore _ZN10UberShaderIDhDhE22sdf_key_fill_highlightEDv4_DhS1_S1_S1_S1_S1_S1_
f16vec4 sdf_key_fill_highlight(f16vec4 src, f16vec4 p0, f16vec4 p1, f16vec4 p2, f16vec4 p3, f16vec4 color0, f16vec4 color1)
{
    float key_limit = float(p0.x);                                         // %9
    float16_t key_a = p0.y;                                                // %10
    f16vec2 key_dir = f16vec2(p0.w, p1.x);                                 // %11
    float fill_limit = float(p1.y);                                        // %13
    float16_t fill_a = p1.z;                                               // %14
    f16vec2 fill_dir = p2.xy;                                              // %15
    float weight = float(p2.z);                                            // %17
    float offset_d = float(-(p2.w + src.x));                               // %20..%22
    f16vec2 gradient = src.yz;                                             // %23
    float16_t inv_len = 1.0hf / sqrt(dot(gradient, gradient));            // %24..%26
    f16vec2 normal = f16vec2(inv_len) * gradient;                          // %29
    float scale = float(p3.x) != 0.0 ? float(inv_len) : 1.0;               // %31..%34: air.convert.u.i1.f.f32
    float d = scale * offset_d;                                            // %35
    float width = max(fwidthFine(d), kSdfEdgeWidthFloor);                  // %43, %44 (and %71, %72)

    float16_t key_dot = dot(key_dir, normal);                              // %36
    float key_band = sdf_lobe_band(d, key_limit, weight, width, true);     // %37..%53
    float16_t key = float16_t(key_band * float(sdf_lobe_angle(key_dot, key_a))); // %54..%61
    bool beyond = d < -5.0;                                                // %62
    key = beyond ? 0.0hf : key;                                            // %63

    float16_t fill_dot = dot(fill_dir, normal);                            // %64
    float fill_band = sdf_lobe_band(d, fill_limit, weight, width, true);   // %65..%81
    float16_t fill = float16_t(fill_band * float(sdf_lobe_angle(fill_dot, fill_a))); // %82..%89
    fill = beyond ? 0.0hf : fill;                                          // %90

    if (fill + key < kEpsilon)                                             // %91, %92
        discard;                                                           // air.discard_fragment

    float16_t key_amount = float16_t((1.0 - float(key)) * float(p0.z) + 1.0);  // %96..%102
    float16_t key_out = key / max(key_amount, kEpsilon);                       // %103, %104
    float16_t fill_amount = float16_t((1.0 - float(fill)) * float(p1.w) + 1.0); // %105..%110
    float16_t fill_out = fill / max(fill_amount, kEpsilon);                     // %111, %112
    return f16vec4(fill_out) * color1 + f16vec4(key_out) * color0;              // %113..%119
}

//@re D QuartzCore _ZN10UberShaderIDhDhE24sdf_diffuse_kf_highlightEDv4_DhS1_S1_S1_S1_S1_S1_S1_
f16vec4 sdf_diffuse_kf_highlight(f16vec4 src, f16vec4 p0, f16vec4 p1, f16vec4 p2, f16vec4 p3, f16vec4 p4, f16vec4 color0,
                                 f16vec4 color1)
{
    float key_limit = float(p0.x);                                         // %10
    float16_t key_a = p0.y;                                                // %11
    f16vec2 dir = f16vec2(p0.w, p1.x);                                     // %12
    float fill_limit = float(p1.y);                                        // %14
    float16_t fill_a = p1.z;                                               // %15
    float weight = float(p2.z);                                            // %17
    float offset = float(p2.w);                                            // %19
    float diffuse_key_limit = float(p3.x);                                 // %21
    float16_t diffuse_key_a = p3.y;                                        // %22
    float diffuse_fill_limit = float(p3.w);                                // %24
    float16_t diffuse_fill_a = p4.x;                                       // %25
    float offset_d = float(-src.x) - offset;                               // %26..%29
    f16vec2 gradient = src.yz;                                             // %30
    float16_t inv_len = 1.0hf / sqrt(dot(gradient, gradient));            // %31..%33
    f16vec2 normal = f16vec2(inv_len) * gradient;                          // %36
    float scale = float(p4.z) != 0.0 ? float(inv_len) : 1.0;               // %38..%41: air.convert.u.i1.f.f32
    float d = scale * offset_d;                                            // %42
    float16_t toward = dot(dir, normal);                                   // %43
    float16_t away = -toward;                                              // %44
    float width = max(fwidthFine(d), kSdfEdgeWidthFloor);                  // %51, %52 (and %76, %98, %120)

    float16_t key = float16_t(sdf_lobe_band(d, key_limit, weight, width, true) * float(sdf_lobe_angle(toward, key_a)));
    float16_t fill = float16_t(sdf_lobe_band(d, fill_limit, weight, width, true) * float(sdf_lobe_angle(away, fill_a)));
    float16_t diffuse_key =
        float16_t(sdf_lobe_band(d, diffuse_key_limit, 0.0, width, false) * float(sdf_lobe_angle(toward, diffuse_key_a)));
    float16_t diffuse_fill =
        float16_t(sdf_lobe_band(d, diffuse_fill_limit, 0.0, width, false) * float(sdf_lobe_angle(away, diffuse_fill_a)));

    if (((fill + key) + diffuse_key) + diffuse_fill < kEpsilon || d < -5.0) // %139..%144
        discard;                                                           // air.discard_fragment

    float16_t key_out = key / max(fma(-p0.z, key, p0.z + 1.0hf), kEpsilon);                       // %150..%155
    float16_t fill_out = fill / max(fma(-p1.w, fill, p1.w + 1.0hf), kEpsilon);                    // %149, %156..%160
    float16_t diffuse_key_out = diffuse_key / max(fma(-p3.z, diffuse_key, p3.z + 1.0hf), kEpsilon); // %148, %161..%165
    float16_t diffuse_fill_out = diffuse_fill / max(fma(-p4.y, diffuse_fill, p4.y + 1.0hf), kEpsilon); // %147, %166..%170
    return f16vec4(diffuse_fill_out + fill_out) * color1 + f16vec4(diffuse_key_out + key_out) * color0; // %171..%179
}

// One lobe of light at the edge: sdf_key_fill_highlight's key alone, always over a distance made true by its gradient's length.
//@re D QuartzCore _ZN10UberShaderIDhDhE19sdf_glass_highlightEDv4_DhS1_S1_S1_
f16vec4 sdf_glass_highlight(f16vec4 src, f16vec4 p1, f16vec4 p2, f16vec4 color)
{
    float height = float(p1.x);                                            // %6
    float offset_d = float(-(p2.z + src.x));                               // %13..%15
    f16vec2 gradient = src.yz;                                             // %16
    float16_t inv_len = 1.0hf / sqrt(dot(gradient, gradient));            // %17..%19
    f16vec2 normal = f16vec2(inv_len) * gradient;                          // %22
    float d = float(inv_len) * offset_d;                                   // %24
    float16_t dotted = dot(p1.zw, normal);                                 // %25
    float width = max(fwidthFine(d), kSdfEdgeWidthFloor);                  // %32, %33
    float band = sdf_lobe_band(d, height, float(p2.y), width, true);       // %26..%42
    float16_t lobe = float16_t(band * float(sdf_lobe_angle(dotted, p1.y))); // %43..%50
    lobe = d < -5.0 ? 0.0hf : lobe;                                        // %51, %52
    if (lobe < kEpsilon)                                                   // %53
        discard;                                                           // air.discard_fragment
    float16_t amount = float16_t((1.0 - float(lobe)) * float(p2.x) + 1.0); // %56..%62
    return f16vec4(lobe / max(amount, kEpsilon)) * color;                  // %63..%67
}

// A Gaussian's integral over the distance, by a polynomial over -2..2 of its widths.
//@re D QuartzCore _ZN10UberShaderIDhDhE10sdf_shadowEDv4_DhS1_S1_
f16vec4 sdf_shadow(f16vec4 src, f16vec4 a, f16vec4 color)
{
    float16_t x = float16_t(float((a.z + src.x) * a.w) * float(a.x) - float(a.y)); // %4..%16
    float16_t t = saturate_half(x * 0.25hf + 0.5hf) * 4.0hf - 2.0hf;               // %17..%21
    float16_t t2 = t * t;                                                          // %22
    float16_t c = fma(fma(fma(fma(0.0029544830322265625hf, t2, -0.034454345703125hf), t2, 1.682130e-01hf), t2, -0.560546875hf), t, 0.5hf); // %23..%26
    return f16vec4(c * src.w) * color;                                             // %27..%31
}

// The shadow where the shape itself is not (or is, turned inside), a point past the edge; `shape` is the field at the shape's own place.
//@re D QuartzCore _ZN10UberShaderIDhDhE19sdf_shadow_punchoutEDv4_DhS1_S1_S1_
f16vec4 sdf_shadow_punchout(f16vec4 src, f16vec4 shape, f16vec4 a, f16vec4 color)
{
    float e = float((a.z + shape.x) * a.w);                                // %33..%36
    float width = max(fwidthFine(e), kSdfEdgeWidthFloor);                  // %37, %38
    float16_t cut = float16_t(clamp((1.0 - e) / width + 0.5, 0.0, 1.0) * float(shape.w)); // %39..%46
    return sdf_shadow(src, a, color) * f16vec4(cut);                       // %49
}

// The tail the three analytic image functions share: the box normal `flat_normal` blended with the elliptical one by `w`
// (arg.w), normalized in half, carried through the 2x2 `tr`; the alpha 1.
//@own: the tail rect_sdf_image and both supercircle_sdf_image instances repeat inline in the IR
f16vec4 sdf_image_tail(vec2 p, vec4 arg, vec4 tr, float16_t distance_, f16vec2 flat_normal)
{
    vec2 elliptical = vec2(p.x, arg.x * p.y / arg.y);
    vec2 elliptical_unit = inversesqrt(dot(elliptical, elliptical)) * elliptical;
    f16vec2 elliptical_half = f16vec2(float16_t(elliptical_unit.x), float16_t(elliptical_unit.y));
    f16vec2 blended = mix_air(flat_normal, elliptical_half, f16vec2(float16_t(arg.w)));
    f16vec2 n = inversesqrt(dot(blended, blended)) * blended;                // air.rsqrt.f16
    vec2 nf = vec2(float(n.x), float(n.y));
    return f16vec4(distance_, float16_t(tr.x * nf.x + tr.y * nf.y), float16_t(tr.z * nf.x + tr.w * nf.y), 1.0hf);
}

// Image function 20: the box's distance max(|p| - half size), its axis normal signed by p.
//@re D QuartzCore _ZN2CA3OGL5Metal12ShaderUtils_IDhE14rect_sdf_imageEDv2_fDv4_fS5_
f16vec4 rect_sdf_image(vec2 p, vec4 arg, vec4 tr)
{
    vec2 q = abs(p) - arg.xy;
    float16_t qx = float16_t(q.x);
    float16_t qy = float16_t(q.y);
    f16vec2 sign_ = f16vec2(float16_t(p.x >= 0.0 ? 1.0 : -1.0), float16_t(p.y >= 0.0 ? 1.0 : -1.0));
    f16vec2 axis = qx > qy ? f16vec2(1.0hf, 0.0hf) : f16vec2(0.0hf, 1.0hf);
    return sdf_image_tail(p, arg, tr, max(qx, qy), axis * sign_);
}

// Image function 21: one supercircle corner (arg2.z the radius, arg2.xy the blends) over |p|, its normal signed by p.
//@re D QuartzCore _ZN2CA3OGL5Metal12ShaderUtils_IDhE21supercircle_sdf_imageILb0EEEDv4_DhDv2_fDv4_fS7_S7_
f16vec4 supercircle_sdf_image_equal(vec2 p, vec4 arg, vec4 tr, vec4 arg2)
{
    f16vec3 sc = supercircle_sdf(abs(p), arg.xy, arg2.z, arg2.xy);
    f16vec2 sign_ = f16vec2(float16_t(p.x >= 0.0 ? 1.0 : -1.0), float16_t(p.y >= 0.0 ? 1.0 : -1.0));
    return sdf_image_tail(p, arg, tr, sc.x, sc.yz * sign_);
}

// Image function 22: four supercircle corners (arg2 the radii), the farthest distance kept with its normal mirrored back.
//@re D QuartzCore _ZN2CA3OGL5Metal12ShaderUtils_IDhE21supercircle_sdf_imageILb1EEEDv4_DhDv2_fDv4_fS7_S7_
f16vec4 supercircle_sdf_image_corners(vec2 p, vec4 arg, vec4 tr, vec4 a2)
{
    vec4 sum = vec4(a2.x, a2.x, a2.w, a2.y) + vec4(a2.y, a2.w, a2.z, a2.z);
    vec4 mean = sum * 0.5;
    vec4 ratio = arg.xyxy / mean;
    vec4 f = clamp((vec4(-1.52866495) - ratio) * -1.89155722, 0.0, 1.0);       // 0xBFC3AB4B, 0xBFF21E8C
    f = vec4(mean.x < 0.0 ? f.x : 1.0, mean.y < 0.0 ? f.y : 1.0, mean.z < 0.0 ? f.z : 1.0, mean.w < 0.0 ? f.w : 1.0);
    f16vec3 d0 = supercircle_sdf(p, arg.xy, a2.y, f.xw);
    f16vec3 d1 = supercircle_sdf(vec2(-p.x, p.y), arg.xy, a2.x, f.xy);
    f16vec3 best = d1.x > d0.x ? f16vec3(d1.x, -d1.y, d1.z) : d0;
    f16vec3 d2 = supercircle_sdf(vec2(p.x, -p.y), arg.xy, a2.z, f.zw);
    best = d2.x > best.x ? f16vec3(d2.x, d2.y, -d2.z) : best;
    f16vec3 d3 = supercircle_sdf(vec2(-p.x, -p.y), arg.xy, a2.w, f.zy);
    best = d3.x > best.x ? f16vec3(d3.x, -d3.y, -d3.z) : best;
    return sdf_image_tail(p, arg, tr, best.x, best.yz);
}

// Image function 46 (QuartzCore.default_mod237): the field an SDF element's contents hold, a texel `t` through the float4 `a`
// LayerNode::apply wrote (one - zero, zero, n, g): the distance a.x * t.x + a.y in float, the gradient a.z * t.yz + a.w in half, alpha 1.
//@re D QuartzCore _ZN2CA3OGL5Metal12ShaderUtils_IDhE14sdf_rgba_imageEDv4_DhDv4_f
f16vec4 sdf_rgba_image(f16vec4 t, vec4 a)
{
    float16_t distance_ = float16_t(a.x * float(t.x) + a.y);                                // %3..%9
    f16vec2 gradient = f16vec2(float16_t(a.z)) * t.yz + f16vec2(float16_t(a.w));            // %11..%21
    return f16vec4(distance_, gradient, 1.0hf);
}

// Image 0 of fixed_frag_lph_cph with the constants above: the analytic field of image function 20, 21 or 22, the sample through
// image function 46, or the sample.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_image0(vec2 texcoord0A)
{
    f16vec4 image0;
    if (fc_image_function0 == 20u)
        image0 = rect_sdf_image(texcoord0A, uber_uniforms.image_args[0], uber_uniforms.image_args[1]);
    else if (fc_image_function0 == 21u)
        image0 = supercircle_sdf_image_equal(texcoord0A, uber_uniforms.image_args[0], uber_uniforms.image_args[1],
                                             uber_uniforms.image_args[2]);
#ifdef UBER_SDF_EFFECT_ANALYTIC
    else
#else
    else if (fc_image_function0 == 22u)
#endif
        image0 = supercircle_sdf_image_corners(texcoord0A, uber_uniforms.image_args[0], uber_uniforms.image_args[1],
                                               uber_uniforms.image_args[2]);
#ifndef UBER_SDF_EFFECT_ANALYTIC
    else if (fc_image_function0 == 46u)
        image0 = sdf_rgba_image(f16vec4(texture(sampler2D(img_tex_0A, img_samp_0), texcoord0A, uber_lod_bias)), uber_uniforms.image_args[0]);
    else
        image0 = f16vec4(texture(sampler2D(img_tex_0A, img_samp_0), texcoord0A, uber_lod_bias));
#endif
    return image0;
}

// fixed_frag_lph_cph with the constants above: color(0) of the draw.
//@re D QuartzCore fixed_frag_lph_cph
f16vec4 uber_sdf_effect(vec2 texcoord0A)
{
    f16vec4 image0 = uber_image0(texcoord0A);
    if (fc_texture_function == 63u)
        return sdf_shadow(image0, uber_uniforms.function_args[0], uber_uniforms.function_args[1]);
    // Image 1 is the same field without the shadow's offset, which is 0 here (ShadowAndHighlight.h).
    if (fc_texture_function == 64u)
        return sdf_shadow_punchout(image0, image0, uber_uniforms.function_args[0], uber_uniforms.function_args[1]);
    if (fc_texture_function == 65u)
        return sdf_glass_highlight(image0, uber_uniforms.function_args[0], uber_uniforms.function_args[1], uber_uniforms.function_args[2]);
    if (fc_texture_function == 68u)
        return sdf_diffuse_kf_highlight(image0, uber_uniforms.function_args[0], uber_uniforms.function_args[1],
                                        uber_uniforms.function_args[2], uber_uniforms.function_args[3],
                                        uber_uniforms.function_args[4], uber_uniforms.function_args[5],
                                        uber_uniforms.function_args[6]);
    return sdf_key_fill_highlight(image0, uber_uniforms.function_args[0], uber_uniforms.function_args[1],
                                  uber_uniforms.function_args[2], uber_uniforms.function_args[3],
                                  uber_uniforms.function_args[4], uber_uniforms.function_args[5]);
}

#endif
