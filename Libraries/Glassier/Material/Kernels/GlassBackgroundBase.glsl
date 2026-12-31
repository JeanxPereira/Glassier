// `glass_background_base<C, R, E>` (the `half` instance) of QuartzCore's default.metallib and the functions it calls,
// transcribed from the metallib's LLVM IR (glass_background_all_lph; the other seven C/R/E
// instances are the same template with branches off, read in `glass_background_{minimal,e,r,re,c,ce,cr}_lph`). C, R and E are
// specialization constants (constant_id 0, 1, 2); a branch the template compiles out is an `if (C)`, `if (R)` or `if (E)`
// here, in the position the IR has it, and where an instance computes a value differently (the blur radius without R is a
// half product, with R a float one) both forms are written.
//
// The kernel computes in `half`: every `half` of the IR is a float16_t here and every `fptrunc` / `fpext` sits where the IR
// has it (GlassHalf.glsl). The `half` fields of GlassBackgroundUniforms are read as float16_t from the buffer.
//
// What the includer provides before this file:
//   * the buffer block instance `u`, with the members of GlassBackgroundUniforms.glsl at Apple's offsets;
//   * nothing else: `u_ext`, `edr_scale` and `source_texture` are declared here.
// The glass_background_base_tex / glass_background_base_inl wrapper reads the SDF; this function turns it into the colour.
// The sampler state is the pipeline's: Apple's `__air_sampler_state` for the source texture is clamp_to_edge, linear
// min/mag, linear mips. No Apple symbol exists for the helpers that the IR inlines; their comments say so.

#ifndef GLASS_BACKGROUND_BASE_GLSL
#define GLASS_BACKGROUND_BASE_GLSL

#include "GlassHalf.glsl"

// The three template parameters of `glass_background_base<C, R, E>`.
layout(constant_id = 0) const bool C = false;
layout(constant_id = 1) const bool R = false;
layout(constant_id = 2) const bool E = false;

// fragment texture(3): a Metal texture index i is binding 64 + i (buffer i: 32 + i, sampler i: 192 + i)
layout(binding = 67) uniform sampler2D source_texture;

// The backdrop's coordinate pulled by a refraction. Apple adds in half, and that is kept; past 2048 pixels a half's step near 1 is more than a
// pixel and the refracted edge comes out in stairs, so there the sum is a float's.
//@own: Apple's half sum, and a float's for a backdrop too large for it
vec2 pulled_uv(vec2 uv, f16vec2 pull)
{
    ivec2 size = textureSize(source_texture, 0);
    return max(size.x, size.y) > 2048 ? uv + vec2(pull) : vec2(f16vec2(uv) + pull);
}

#include "GlassAberrate.glsl"

// `GlassBackgroundUniformsExt`, argument `u_ext` (28 bytes). The five bools are bytes 20..24;
// the buffer is read as the two words that hold them.
// fragment buffer(9): binding 32 + 9
layout(std430, binding = 41) readonly buffer GlassBackgroundUniformsExtBlock
{
    layout(offset = 0)  float inv_aberration_height;
    layout(offset = 4)  float aberration_offset;
    layout(offset = 8)  float sdr_white_value;
    layout(offset = 12) float clamp_limit;
    layout(offset = 16) float face_color_matrix_max_luma_complement;
    layout(offset = 20) uint  ext_bools0;   // preserve_hue, blur_fill_enabled, stroke_mode, highlight_extension
    layout(offset = 24) uint  ext_bools1;   // wants_highlight_bias_correction
} u_ext;

// Argument `edr_scale`: a `half` (two bytes the context writes with encode_edr_resolve).
// fragment buffer(6): binding 32 + 6
layout(std430, binding = 38) readonly buffer EdrScaleBlock
{
    float16_t edr_scale;
};

bool preserve_hue()                    { return (u_ext.ext_bools0 & 0x000000FFu) != 0u; }
bool blur_fill_enabled()               { return (u_ext.ext_bools0 & 0x0000FF00u) != 0u; }
bool stroke_mode()                     { return (u_ext.ext_bools0 & 0x00FF0000u) != 0u; }
uint highlight_extension()             { return (u_ext.ext_bools0 >> 24) & 0xFFu; }
bool wants_highlight_bias_correction() { return (u_ext.ext_bools1 & 0x000000FFu) != 0u; }

// The distance profile every edge effect shares: a quarter circle, 1 - sqrt((2 - s) s) with s = saturate(inv_height *
// -distance), times the effect's amount, all in half. Inlined in the IR for the inner and outer refraction, the edge bleed,
// the shadow and the aberration.
//@re D QuartzCore _Z21glass_background_baseILb1ELb1ELb1EEDv4_DhDv2_fDv2_DhS2_DhDhS1_DhDhN5metal9texture2dIDhLNS3_6accessE0ELNS3_16memory_coherenceE0EvEERU11MTLconstantK23GlassBackgroundUniformsRU11MTLconstantK26GlassBackgroundUniformsExtRU11MTLconstantKDh
float16_t circle_falloff(float16_t amount, float16_t inv_height, float16_t negated_distance)
{
    float16_t s = saturate_half(inv_height * negated_distance);
    float16_t circle = saturate_half(sqrt((2.0hf - s) * s));
    return amount - circle * amount;
}

// The smooth ramp the IR inlines at the ring shadow (twice) and the shadow, after the caller scaled its input (by
// 0xH31A8 for the ring shadow, 0xH3400 for the shadow): an odd polynomial in v = 4 saturate(t + 0.5) - 2, in half
// arithmetic. Apple's source name is not in the binary.
//@re D QuartzCore _Z21glass_background_baseILb1ELb1ELb1EEDv4_DhDv2_fDv2_DhS2_DhDhS1_DhDhN5metal9texture2dIDhLNS3_6accessE0ELNS3_16memory_coherenceE0EvEERU11MTLconstantK23GlassBackgroundUniformsRU11MTLconstantK26GlassBackgroundUniformsExtRU11MTLconstantKDh
float16_t inlined_edge_curve(float16_t scaled)
{
    float16_t s = saturate_half(scaled + 0.5hf);
    float16_t v = s * 4.0hf + -2.0hf;
    float16_t v2 = v * v;
    float16_t p0 = fma(0.0029544830322265625hf, v2, -0.034454345703125hf);   // 0xH1A0D, 0xHA869
    float16_t p1 = fma(p0, v2, 0.168212890625hf);                            // 0xH3162
    float16_t p2 = fma(p1, v2, -0.560546875hf);                              // 0xHB87C
    return fma(p2, v, 0.5hf);
}

// A colour matrix of three half4 rows (xyz the weights, w the offset): the face and bleed matrices of
// GlassBackgroundUniforms.
//@re D QuartzCore _Z21glass_background_baseILb1ELb1ELb1EEDv4_DhDv2_fDv2_DhS2_DhDhS1_DhDhN5metal9texture2dIDhLNS3_6accessE0ELNS3_16memory_coherenceE0EvEERU11MTLconstantK23GlassBackgroundUniformsRU11MTLconstantK26GlassBackgroundUniformsExtRU11MTLconstantKDh
f16vec3 apply_color_matrix(f16vec3 c, f16vec4 cm0, f16vec4 cm1, f16vec4 cm2)
{
    f16vec3 m = f16vec3(dot(c, cm0.xyz), dot(c, cm1.xyz), dot(c, cm2.xyz));
    return m + f16vec3(cm0.w, cm1.w, cm2.w);
}

// The face colour with its luma complement folded in (`face_color_matrix_max_luma_complement`).
//@re D QuartzCore _Z21glass_background_baseILb1ELb1ELb1EEDv4_DhDv2_fDv2_DhS2_DhDhS1_DhDhN5metal9texture2dIDhLNS3_6accessE0ELNS3_16memory_coherenceE0EvEERU11MTLconstantK23GlassBackgroundUniformsRU11MTLconstantK26GlassBackgroundUniformsExtRU11MTLconstantKDh
f16vec3 face_luma_complement(f16vec3 rgb, float16_t complement)
{
    float16_t luma = dot(f16vec3(0.212646484375hf, 0.71533203125hf, 0.07220458984375hf), rgb);   // 0xH32CE, 0xH39B9, 0xH2C9F
    float16_t l = luma * complement;
    float16_t s = saturate_half(1.0hf - l);
    f16vec3 scaled = f16vec3(s) * rgb;
    float16_t k = (1.0hf - s) * 0.300048828125hf + 1.0hf;                                        // 0xH34CD
    float16_t lift = s * luma;
    return mix_air(f16vec3(lift), scaled, f16vec3(k));
}

// The IR's parameters carry no names: `uv` is the backdrop coordinate, `shadow_sdf` and `ring_sdf` the (distance, alpha) the
// wrapper sampled at the shadow and ring offsets, `signed_distance` and `distance_width` the SDF value and max(fwidth(distance),
// 1e-4), `gradient` its direction, `coverage` the anti-aliased inside mask, `sdf_alpha` the SDF texel's alpha.
//@re D QuartzCore _Z21glass_background_baseILb1ELb1ELb1EEDv4_DhDv2_fDv2_DhS2_DhDhS1_DhDhN5metal9texture2dIDhLNS3_6accessE0ELNS3_16memory_coherenceE0EvEERU11MTLconstantK23GlassBackgroundUniformsRU11MTLconstantK26GlassBackgroundUniformsExtRU11MTLconstantKDh
f16vec4 glass_background_base(vec2 uv, f16vec2 shadow_sdf, f16vec2 ring_sdf, float16_t signed_distance,
                              float16_t distance_width, vec2 gradient, float16_t coverage, float16_t sdf_alpha)
{
    vec4 dm = u.displacement_mat;
    f16vec2 displaced_gradient = f16vec2(float16_t(dot(gradient, dm.xy)), float16_t(dot(gradient, dm.zw)));
    ivec2 size = textureSize(source_texture, 0);
    f16vec2 texel = f16vec2(0.25hf) / f16vec2(float16_t(size.x), float16_t(size.y));

    // The key-fill highlight (C).
    float16_t key_fill = 0.0hf;
    if (C)
    {
        float16_t height = u.key_fill_highlight_height;
        if (height > 0.0hf)
        {
            float16_t effect_distance = u.key_fill_highlight_effect_offset + signed_distance;
            float16_t neg_effect = -effect_distance;
            float16_t half_width = distance_width * 0.5hf;
            bool stroke = stroke_mode();
            bool inside_stroke = coverage >= 1.0hf;
            bool band_end = (height + half_width) <= neg_effect;
            bool outside = !stroke ? band_end : inside_stroke;
            bool skip = effect_distance >= half_width || outside;
            if (!skip && float(sdf_alpha) != 0.0)
            {
                float16_t inv_width = 1.0hf / distance_width;
                float16_t shape;
                if (!stroke)
                {
                    float16_t one_minus = 1.0hf - saturate_half(neg_effect / height);
                    float16_t step_value = float(one_minus) != 0.0 ? 1.0hf : 0.0hf;
                    shape = mix_air(step_value, one_minus, 0.75hf);
                }
                else
                {
                    shape = 1.0hf;
                }
                float16_t inner;
                if (!stroke)
                {
                    inner = saturate_half(fma(effect_distance + height, inv_width, 0.5hf));
                }
                else
                {
                    inner = 1.0hf - coverage;
                }
                float16_t weight = shape * sdf_alpha;
                float16_t outer = saturate_half(fma(neg_effect, inv_width, 0.5hf));
                float16_t intensity = weight * inner * outer;
                float16_t spread = u.key_fill_highlight_spread;
                float16_t inv_range = 1.0hf / max(1.0hf - spread, kEpsilon);
                float16_t along = dot(u.key_fill_highlight_dir, f16vec2(gradient));
                f16vec2 lit = clamp((f16vec2(along, -along) - f16vec2(spread)) * f16vec2(inv_range), f16vec2(0.0hf), f16vec2(1.0hf))
                            * f16vec2(intensity);
                float16_t amount = u.key_fill_highlight_amount;
                f16vec2 denom = max(f16vec2(amount) * (f16vec2(1.0hf) - lit) + f16vec2(1.0hf), f16vec2(kEpsilon));
                f16vec2 q = lit / denom;
                key_fill = q.x + q.y;
            }
        }
    }

    // The ring shadow (C).
    float16_t ring = 0.0hf;
    if (u.ring_shadow_opacity > 0.0hf)
    {
        if (coverage > 0.0hf || u.ring_shadow_mask < 1.0hf)
        {
            if (C)
            {
                float16_t inv_radius = 1.0hf / max(u.ring_shadow_radius, kEpsilon);
                float16_t a = inv_radius * ring_sdf.x;
                float16_t b = a + u.ring_shadow_stroke_width * inv_radius;
                float16_t c1 = inlined_edge_curve(a * 0.1767578125hf);               // 0xH31A8
                float16_t c2 = inlined_edge_curve(b * 0.1767578125hf);
                float16_t band = saturate_half(c1 - c2);
                float16_t masked = mix_air(1.0hf, coverage, u.ring_shadow_mask);
                ring = u.ring_shadow_opacity * ring_sdf.y * band * masked;
            }
        }
    }

    // The shadow, below the glass (coverage < 1).
    f16vec4 shadow_color = f16vec4(0.0hf);
    if (coverage < 1.0hf)
    {
        float16_t shadow_distance = u.shadow_dist_offset + signed_distance;
        vec2 shadow_uv = vec2(0.0);
        if (E)
        {
            float16_t shadow_k = circle_falloff(float16_t(u.shadow_amount), float16_t(u.shadow_inv_height), -shadow_distance);
            shadow_uv = pulled_uv(uv, f16vec2(shadow_k) * displaced_gradient);
        }
        float16_t curve = inlined_edge_curve(float16_t(u.shadow_inv_radius * float(shadow_sdf.x)) * 0.25hf);
        float16_t shadow = curve * shadow_sdf.y * u.shadow_opacity;
        if (coverage == 0.0hf && shadow < kEpsilon && key_fill < kEpsilon && ring < kEpsilon)
        {
            discard;
        }
        f16vec4 shadow_face;
        float contribution = E ? u.shadow_contribution : 0.0;
        if (contribution > 0.00010001659393310547)                                   // 0x3F1A380000000000, half epsilon as a float
        {
            f16vec4 s = sample_half4_level(source_texture, shadow_uv, blur_lod(float16_t(u.shadow_blur_radius)));
            float16_t a = max(s.w, kEpsilon);
            f16vec3 c = flush_to_zero(s.xyz / f16vec3(a));
            f16vec3 m = f16vec3(dot(c, u.shadow_cm0.xyz), dot(c, u.shadow_cm1.xyz), dot(c, u.shadow_cm2.xyz));
            float16_t contribution_half = float16_t(contribution);
            f16vec3 t = m * f16vec3(contribution_half);
            f16vec3 offs = f16vec3(u.shadow_cm0.w, u.shadow_cm1.w, u.shadow_cm2.w);
            shadow_face = f16vec4(t + offs, mix_air(float16_t(u.shadow_face_opacity), 1.0hf, contribution_half));
        }
        else
        {
            shadow_face = f16vec4(u.shadow_cm0.w, u.shadow_cm1.w, u.shadow_cm2.w, float16_t(u.shadow_face_opacity));
        }
        shadow_color = shadow_face * f16vec4(shadow);
    }

    // The glass itself (coverage > 0).
    f16vec4 fill = f16vec4(0.0hf);
    if (coverage > 0.0hf)
    {
        float16_t neg_distance = -signed_distance;

        // Where the backdrop is read from, and how blurred (R): the blur radius falls off across the four distance stops,
        // and the coordinate is pulled by the inner refraction (a half coordinate). Without R the radius is the half
        // product of the first stop's alpha and the radius, and the coordinate is the float one.
        float16_t blur;
        f16vec2 sample_pull = f16vec2(0.0hf);
        vec3 stop_inv_span = vec3(0.0);
        vec3 stop_offset = vec3(0.0);
        f16vec3 stop_alpha = f16vec3(0.0hf);
        if (R)
        {
            float16_t inner_k = circle_falloff(float16_t(u.inner_refraction_amount), float16_t(u.inner_refraction_inv_height), neg_distance);
            float16_t refracted_distance = inner_k + signed_distance;
            vec3 dist_a = vec3(float(u.blur_dist0), float(u.blur_dist1), float(u.blur_dist2));
            vec3 dist_b = vec3(float(u.blur_dist1), float(u.blur_dist2), float(u.blur_dist3));
            vec3 span = dist_b - dist_a;
            stop_inv_span = vec3(1.0) / span;
            stop_offset = -dist_a / span;
            f16vec3 t = f16vec3(clamp(fma(vec3(float(refracted_distance)), stop_inv_span, stop_offset), 0.0, 1.0));
            stop_alpha = f16vec3(u.blur_alpha1, u.blur_alpha2, u.blur_alpha3);
            f16vec3 weighted = stop_alpha * t;
            float16_t remaining = u.blur_alpha0 - ((weighted.x + weighted.y) + weighted.z);
            blur = float16_t(u.blur_radius * float(remaining));
            sample_pull = f16vec2(inner_k) * displaced_gradient;
        }
        else
        {
            blur = u.blur_alpha0 * float16_t(u.blur_radius);
        }
        vec2 sample_uv = R ? pulled_uv(uv, sample_pull) : uv;

        f16vec4 backdrop;
        if (R && E && u.aberration_amount != 0.0hf)
        {
            vec2 dir = vec2(u.aberration_dir);
            vec2 m0 = vec2(dot(dm.xy, dir), dir.x * dm.y - dir.y * dm.x);
            vec2 m1 = vec2(dot(dm.zw, dir), dir.x * dm.w - dir.y * dm.z);
            vec2 along = vec2(dot(m1, gradient), dot(m0, gradient));
            float16_t k = circle_falloff(u.aberration_amount, float16_t(u_ext.inv_aberration_height),
                                         float16_t(float(neg_distance) - u_ext.aberration_offset));
            backdrop = aberrate_texture(sample_uv, vec2(float(k)) * along, true, true, blur, texel);
        }
        else
        {
            f16vec4 s = sample_half4_level(source_texture, sample_uv, blur_lod(blur));
            backdrop = f16vec4(flush_to_zero(s.xyz), s.w);
        }

        float16_t backdrop_alpha = max(backdrop.w, kEpsilon);
        f16vec3 rgb = backdrop.xyz / f16vec3(backdrop_alpha);
        fill = f16vec4(rgb, 1.0hf);

        // Blur fill (C).
        if (C && blur_fill_enabled())
        {
            float16_t lod = blur_lod(u.blur_fill_blur_radius);
            f16vec2 o = f16vec2(lod) * texel;
            vec2 offs = vec2(float(o.x), float(o.y));
            f16vec4 s0 = sample_half4_level(source_texture, offs + uv, lod);
            f16vec4 s1 = sample_half4_level(source_texture, -offs + uv, lod);
            f16vec4 avg = (s1 + s0) * 0.5hf;
            float16_t a = max(avg.w, kEpsilon);
            f16vec3 c = flush_to_zero(avg.xyz / f16vec3(a));
            f16vec3 lo = min(rgb, c);
            f16vec3 hi = max(rgb, c);
            float16_t darken = u.blur_fill_darken_opacity;
            float16_t lighten = u.blur_fill_lighten_opacity;
            f16vec3 mixed = f16vec3(lighten) * hi + f16vec3(darken) * lo;
            f16vec3 rest = f16vec3(1.0hf - (darken + lighten)) * rgb;
            mixed = mixed + rest;
            f16vec3 result = mix_air(mixed, c, f16vec3(u.blur_fill_normal_opacity));
            fill = f16vec4(result, 1.0hf);
        }

        // The outer refraction (R): a second read of the backdrop, pulled by its own falloff.
        if (R && u.refraction_opacity > 0.0hf)
        {
            float16_t outer_k = circle_falloff(float16_t(u.outer_refraction_amount), float16_t(u.outer_refraction_inv_height), neg_distance);
            float16_t outer_distance = outer_k + signed_distance;
            f16vec3 t = f16vec3(clamp(fma(vec3(float(outer_distance)), stop_inv_span, stop_offset), 0.0, 1.0));
            f16vec3 weighted = t * stop_alpha;
            float16_t remaining = u.blur_alpha0 - ((weighted.x + weighted.y) + weighted.z);
            float16_t outer_blur = float16_t(u.blur_radius * float(remaining));
            vec2 outer_uv = pulled_uv(uv, f16vec2(outer_k) * displaced_gradient);
            f16vec4 s = sample_half4_level(source_texture, outer_uv, blur_lod(outer_blur));
            f16vec4 refracted = f16vec4(flush_to_zero(s.xyz), s.w);
            float th0 = u.refraction_threshold0;
            float span = u.refraction_threshold1 - th0;
            float inv_span = 1.0 / span;
            float off = -th0 / span;
            float16_t f = u.refraction_opacity * float16_t(clamp(fma(float(signed_distance), inv_span, off), 0.0, 1.0));
            fill = mix_air(fill, refracted, f16vec4(f));
        }

        // The face colour (u.face_cm*).
        float16_t face = u.face_opacity;
        if (face > 0.0hf)
        {
            f16vec3 base = fill.xyz;
            f16vec3 face_in = base;
            float complement = u_ext.face_color_matrix_max_luma_complement;
            if (complement > 0.0)
            {
                face_in = face_luma_complement(base, float16_t(complement));
            }
            f16vec3 matrixed = apply_color_matrix(face_in, u.face_cm0, u.face_cm1, u.face_cm2);
            f16vec3 result = mix_air(base, matrixed, f16vec3(face));
            fill = f16vec4(result, fill.w);
        }

        // The edge bleed (E).
        if (E)
        {
            float16_t bleed_k = circle_falloff(float16_t(u.edge_bleed_amount), float16_t(u.edge_bleed_inv_height), neg_distance);
            vec2 bleed_uv = pulled_uv(uv, f16vec2(bleed_k) * displaced_gradient);
            f16vec4 s = sample_half4_level(source_texture, bleed_uv, blur_lod(float16_t(u.edge_bleed_blur_radius)));
            float16_t a = max(s.w, kEpsilon);
            f16vec3 c = flush_to_zero(s.xyz / f16vec3(a));
            f16vec3 bleed = apply_color_matrix(c, u.bleed_cm0, u.bleed_cm1, u.bleed_cm2);
            float bd0 = float(u.edge_bleed_dist0);
            float span = float(u.edge_bleed_dist1) - bd0;
            float inv_span = 1.0 / span;
            float off = -bd0 / span;
            float16_t ramp = float16_t(clamp(fma(float(signed_distance), inv_span, off), 0.0, 1.0));
            float16_t opacity = u.edge_bleed_opacity;
            f16vec3 current = fill.xyz;
            float16_t luma = saturate_half(dot(current, f16vec3(0.2125244140625hf, 0.71533203125hf, 0.07208251953125hf)));   // 0xH32CD, 0xH39B9, 0xH2C9D
            float16_t x = u.bleed_darken.x * luma + u.bleed_darken.y;
            float16_t x2 = x * x;
            float16_t y = x2 * ramp;
            float16_t y2 = y * y;
            float16_t z = y2 * opacity;
            f16vec3 result = mix_air(current, bleed, f16vec3(z));
            fill = f16vec4(result, fill.w);
        }
    }

    f16vec4 color = mix_air(shadow_color, fill, f16vec4(coverage));
    if (C)
    {
        color = color * f16vec4(1.0hf - ring) + f16vec4(0.0hf, 0.0hf, 0.0hf, ring);
    }

    // The key-fill highlight over the result (C).
    if (C && key_fill > kEpsilon)
    {
        f16vec3 over_rgb = color.xyz;
        float16_t over_alpha = color.w;
        f16vec4 backdrop_color = f16vec4(0.0hf);
        f16vec3 lit = over_rgb;
        if (over_alpha < 1.0hf)
        {
            f16vec4 s = sample_half4_level(source_texture, uv, max(0.0hf, log2(1.0hf)));
            float16_t a = max(s.w, kEpsilon);
            f16vec3 c = flush_to_zero(s.xyz / f16vec3(a));
            backdrop_color = f16vec4(c, 1.0hf);
            f16vec3 tinted = c;
            float16_t face = u.face_opacity;
            if (face > 0.0hf)
            {
                f16vec3 face_in = c;
                float complement = u_ext.face_color_matrix_max_luma_complement;
                if (complement > 0.0)
                {
                    face_in = face_luma_complement(c, float16_t(complement));
                }
                f16vec3 matrixed = apply_color_matrix(face_in, u.face_cm0, u.face_cm1, u.face_cm2);
                if (wants_highlight_bias_correction())
                {
                    if (u.key_fill_highlight_color_bias < 0.0hf)
                    {
                        matrixed = min(matrixed, c);
                    }
                    else
                    {
                        matrixed = max(matrixed, c);
                    }
                }
                tinted = mix_air(c, matrixed, f16vec3(face * key_fill));
            }
            lit = tinted * f16vec3(1.0hf - over_alpha) + over_rgb;
        }
        float16_t bias = u.key_fill_highlight_color_bias * key_fill;
        f16vec3 curve = fma(f16vec3(-2.0hf), lit, f16vec3(3.0hf));
        f16vec3 shaped = fma(f16vec3(bias), curve, f16vec3(1.0hf)) * lit;
        float16_t extension = float16_t(int(highlight_extension())) * key_fill;
        float over_alpha_f = float(over_alpha);
        float16_t new_alpha = float16_t((1.0 - over_alpha_f) * float(extension) + over_alpha_f);
        float16_t inv_new = 1.0hf - new_alpha;
        f16vec3 rgb_out = shaped - f16vec3(inv_new) * backdrop_color.xyz;
        color = f16vec4(rgb_out, new_alpha);
    }

    // The holding tone: toward the SDR white of the display.
    if (u.holding_tone_opacity > 0.0hf)
    {
        float16_t t = saturate_half((signed_distance - u.sdr_shadow_dist0) * u.sdr_shadow_inv);
        float16_t falloff = 1.0hf - t;
        float16_t white = float16_t(u_ext.sdr_white_value);
        float16_t a = color.w;
        float16_t a_floor = max(a, kEpsilon);
        f16vec3 scaled = f16vec3(white) * color.xyz;
        float16_t a_sat = saturate_half(a);
        f16vec3 toned = (scaled * f16vec3(a_sat)) / f16vec3(a_floor);
        f16vec4 target = f16vec4(toned, a_sat);
        color = mix_air(color, target, f16vec4(falloff * u.holding_tone_opacity));
    }

    // The clamp limit.
    float limit = u_ext.clamp_limit;
    if (limit > 0.0)
    {
        if (preserve_hue())
        {
            float16_t limit_half = float16_t(limit);
            float16_t a_floor = max(color.w, kEpsilon);
            f16vec3 unit = color.xyz / f16vec3(a_floor);
            float16_t peak = max(max(unit.x, unit.y), unit.z);
            if (peak > limit_half)
            {
                unit = f16vec3(limit_half / peak) * unit;
            }
            color = f16vec4(unit * f16vec3(color.w), color.w);
        }
        else
        {
            float16_t a_floor = max(color.w, kEpsilon);
            f16vec3 unit = color.xyz / f16vec3(a_floor);
            f16vec3 clamped = clamp(unit, f16vec3(-0.75hf), f16vec3(float16_t(limit)));
            color = f16vec4(clamped * f16vec3(color.w), color.w);
        }
    }

    return f16vec4(f16vec3(edr_scale) * color.xyz, color.w);
}

#endif
