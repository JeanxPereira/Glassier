// The analytic SDF of the `glass_*_sdf_lph` kernels, transcribed from the metallib's LLVM IR
// (glass_background_sdf_all_lph): `compute_sdf_with_mode` and the `supercircle_sdf` it calls.
// `SdfFragmentUniforms` is three float4; the metallib names its fields `arg`, `tr` and `arg2` (the struct_type_info of the
// `sdf` member of `GlassBackgroundUniformsSdf`). `arg` is the half size (xy), the mode (z) and the weight between the box
// normal and the radial one (w); `tr` the 2x2 that carries the normal into the layer's gradient; `arg2` the corner radii.
// The coordinates and the supercircle's curve are float; the distance, the normal and the gradient it returns are half.
//
// The includer declares nothing else: GlassHalf.glsl comes in through GlassBackgroundBase.glsl / GlassForegroundBase.glsl.

#ifndef GLASS_SDF_GLSL
#define GLASS_SDF_GLSL

struct SdfFragmentUniforms
{
    vec4 arg;
    vec4 tr;
    vec4 arg2;
};

//@re D QuartzCore _ZN2CA3OGL5Metal12ShaderUtils_IDhE15supercircle_sdfEDv2_fS4_fS4_
f16vec3 supercircle_sdf(vec2 p, vec2 half_size, float radius, vec2 blend)
{
    float abs_radius = abs(radius);
    float scaled = abs_radius * 1.52866495;                                // 0x3FF8756960000000
    float widest = max(blend.x, blend.y);
    float corner = mix_air(scaled, abs_radius, widest);
    vec2 corner_offset = vec2(corner) + (p - half_size);
    vec2 normalized = ((p - half_size) + vec2(scaled)) / vec2(scaled);
    vec2 positive = abs(max(vec2(0.0), normalized));
    float length_ = sqrt(dot(positive, positive));
    float larger = max(positive.x, positive.y);
    float smaller = min(positive.x, positive.y);
    float ratio = clamp(smaller / larger, 0.0, 1.0);
    ratio = larger == 0.0 ? 0.0 : ratio;
    float poly = ratio * 0.926054001;                                      // 0x3FEDA23C00000000
    poly = 3.15600991 - poly;                                              // 0x40093F8220000000
    poly = poly * ratio;
    poly = poly + -3.64122009;                                             // 0xC00D213800000000
    poly = poly * ratio;
    poly = poly + 1.26803005;                                              // 0x3FF449D9E0000000
    poly = poly * ratio;
    poly = poly + 0.268530995;                                             // 0x3FD12F9CA0000000
    float ratio2 = ratio * ratio;
    float sat_length = clamp(length_, 0.0, 1.0);
    float outer = length_ + 1.0;
    float shaped = ratio2 * sat_length * poly;
    float falloff = -1.0 / (1.0 - shaped);
    float superellipse = outer + falloff;
    vec2 inner = max(vec2(0.0), positive * 1.52866495 + -0.528665006);     // 0xBFE0EAD2E0000000
    float inner_length = sqrt(dot(inner, inner));
    float circle = inner_length * 0.654165566 + 0.345834434;               // 0x3FE4EEECA0000000, 0x3FD62226C0000000
    float blend_x = mix_air(superellipse, circle, blend.x);
    float blend_y = mix_air(superellipse, circle, blend.y);
    float sign_ = positive.y > positive.x ? 1.0 : -1.0;
    float t = clamp((0.5 - sign_) + sign_ * ratio, 0.0, 1.0);
    float rounded = mix_air(blend_x, blend_y, t) + -1.0;
    float16_t half_rounded = float16_t(rounded);
    vec2 toward = max(vec2(0.0), corner_offset);
    vec2 direction = inversesqrt(dot(toward, toward)) * toward;
    f16vec2 direction_half = f16vec2(float16_t(direction.x), float16_t(direction.y));
    f16vec2 axis = corner_offset.x > corner_offset.y ? f16vec2(1.0hf, 0.0hf) : f16vec2(0.0hf, 1.0hf);
    float16_t scaled_rounded = float16_t(scaled * float(half_rounded));
    float16_t distance_ = min(max(float16_t(corner_offset.x), float16_t(corner_offset.y)), 0.0hf) + scaled_rounded;
    f16vec2 normal = (direction_half.x + direction_half.y) > 0.0hf ? direction_half : axis;
    return f16vec3(distance_, normal);
}

// The IR repeats the tail (the blend of the box normal with the radial one, and the 2x2) at the end of each of its three
// branches; it is one tail here. The trailing `half` argument is `undef` in every call.
//@re D QuartzCore _Z21compute_sdf_with_modeDv2_fiRU11MTLconstantK19SdfFragmentUniformsDh
f16vec4 compute_sdf_with_mode(vec2 p, int mode, SdfFragmentUniforms sdf)
{
    vec4 arg = sdf.arg;
    vec4 tr = sdf.tr;
    float16_t distance_;
    f16vec2 flat_normal;
    if (mode < 4)
    {
        vec2 q = abs(p) - arg.xy;
        float16_t qx = float16_t(q.x);
        float16_t qy = float16_t(q.y);
        f16vec2 sign_ = f16vec2(float16_t(p.x >= 0.0 ? 1.0 : -1.0), float16_t(p.y >= 0.0 ? 1.0 : -1.0));
        f16vec2 axis = qx > qy ? f16vec2(1.0hf, 0.0hf) : f16vec2(0.0hf, 1.0hf);
        distance_ = max(qx, qy);
        flat_normal = axis * sign_;
    }
    else if (mode == 4)
    {
        f16vec3 sc = supercircle_sdf(abs(p), arg.xy, sdf.arg2.z, sdf.arg2.xy);
        f16vec2 sign_ = f16vec2(float16_t(p.x >= 0.0 ? 1.0 : -1.0), float16_t(p.y >= 0.0 ? 1.0 : -1.0));
        flat_normal = sc.yz * sign_;
        distance_ = sc.x;
    }
    else
    {
        vec4 a2 = sdf.arg2;
        vec4 sum = vec4(a2.x, a2.x, a2.w, a2.y) + vec4(a2.y, a2.w, a2.z, a2.z);
        vec4 mean = sum * 0.5;
        vec4 ratio = arg.xyxy / mean;
        vec4 f = clamp((vec4(-1.52866495) - ratio) * -1.89155722, 0.0, 1.0);   // 0xBFF8756960000000, 0xBFFE43D180000000
        f = vec4(mean.x < 0.0 ? f.x : 1.0, mean.y < 0.0 ? f.y : 1.0, mean.z < 0.0 ? f.z : 1.0, mean.w < 0.0 ? f.w : 1.0);
        f16vec3 d0 = supercircle_sdf(p, arg.xy, a2.y, f.xw);
        f16vec3 d1 = supercircle_sdf(vec2(-p.x, p.y), arg.xy, a2.x, f.xy);
        f16vec3 best = d1.x > d0.x ? f16vec3(d1.x, -d1.y, d1.z) : d0;
        f16vec3 d2 = supercircle_sdf(vec2(p.x, -p.y), arg.xy, a2.z, f.zw);
        best = d2.x > best.x ? f16vec3(d2.x, d2.y, -d2.z) : best;
        f16vec3 d3 = supercircle_sdf(vec2(-p.x, -p.y), arg.xy, a2.w, f.zy);
        best = d3.x > best.x ? f16vec3(d3.x, -d3.y, -d3.z) : best;
        distance_ = best.x;
        flat_normal = best.yz;
    }
    vec2 elliptical = vec2(p.x, arg.x * p.y / arg.y);
    vec2 elliptical_unit = inversesqrt(dot(elliptical, elliptical)) * elliptical;
    f16vec2 elliptical_half = f16vec2(float16_t(elliptical_unit.x), float16_t(elliptical_unit.y));
    f16vec2 blended = mix_air(flat_normal, elliptical_half, f16vec2(float16_t(arg.w)));
    f16vec2 n = inversesqrt(dot(blended, blended)) * blended;
    vec2 nf = vec2(float(n.x), float(n.y));
    return f16vec4(distance_, float16_t(tr.x * nf.x + tr.y * nf.y), float16_t(tr.z * nf.x + tr.w * nf.y), 1.0hf);
}

#endif
