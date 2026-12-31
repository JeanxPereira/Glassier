// `aberrate_texture<half>` of QuartzCore's default.metallib, which the background and the foreground glass kernels call: it
// reads the source texture seven times along `dir` (red and green) and four (green and blue) the other way and averages the
// channels apart. Transcribed from the `_lph` IR (the foreground's copy is
// the same function). The includer declares `source_texture` (a sampler2D) before this file and includes GlassHalf.glsl.

#ifndef GLASS_ABERRATE_GLSL
#define GLASS_ABERRATE_GLSL

//@re D QuartzCore _Z16aberrate_textureN5metal9texture2dIDhLNS_6accessE0ELNS_16memory_coherenceE0EvEEDv2_fS4_bbDhDv2_Dh
f16vec4 aberrate_texture(vec2 uv, vec2 dir, bool premultiply, bool blurred, float16_t blur_radius, f16vec2 texel)
{
    float16_t adjusted = blur_adjusted_radius(blur_radius);
    f16vec4 acc = f16vec4(0.0hf);

    // Red and green, along +dir: t = 1, 2/3, 1/3.
    float t = 1.0;
    for (int i = 0; i < 3; ++i)
    {
        vec2 p = vec2(t) * dir + uv;
        f16vec3 rga;
        if (blurred)
        {
            float16_t lod = max(0.0hf, log2(adjusted));
            f16vec2 offset = f16vec2(lod) * texel;
            vec2 o = vec2(float(offset.x), float(offset.y));
            f16vec4 s = sample_half4_level(source_texture, vec2(o.x, o.y) + p, lod);
            s += sample_half4_level(source_texture, vec2(o.x, -o.y) + p, lod);
            s += sample_half4_level(source_texture, vec2(-o.x, o.y) + p, lod);
            s += sample_half4_level(source_texture, vec2(-o.x, -o.y) + p, lod);
            s *= 0.25hf;
            f16vec3 c = flush_to_zero(s.xyz);
            rga = f16vec3(c.x, c.y, s.w);
        }
        else
        {
            f16vec4 s = sample_half4(source_texture, p);
            rga = f16vec3(s.x, s.y, s.w);
        }
        float16_t a = max(rga.z, kEpsilon);
        f16vec2 rg = rga.xy / f16vec2(a);
        acc.x = float16_t(t * float(rg.x) + float(acc.x));
        acc.y = float16_t((1.0 - t) * float(rg.y) + float(acc.y));
        acc.w = rga.z + acc.w;
        t += -0.333333343;                                                 // 0xBFD5555560000000
    }

    // Green and blue, along -dir: t = 0, 1/3, 2/3, 1.
    t = 0.0;
    for (int i = 0; i < 4; ++i)
    {
        vec2 p = uv - vec2(t) * dir;
        f16vec3 gba;
        if (blurred)
        {
            float16_t lod = max(0.0hf, log2(adjusted));
            f16vec2 offset = f16vec2(lod) * texel;
            vec2 o = vec2(float(offset.x), float(offset.y));
            f16vec4 s = sample_half4_level(source_texture, vec2(o.x, o.y) + p, lod);
            s += sample_half4_level(source_texture, vec2(o.x, -o.y) + p, lod);
            s += sample_half4_level(source_texture, vec2(-o.x, o.y) + p, lod);
            s += sample_half4_level(source_texture, vec2(-o.x, -o.y) + p, lod);
            s *= 0.25hf;
            f16vec3 c = flush_to_zero(s.xyz);
            gba = f16vec3(c.y, c.z, s.w);
        }
        else
        {
            f16vec4 s = sample_half4(source_texture, p);
            gba = f16vec3(s.y, s.z, s.w);
        }
        float16_t a = max(gba.z, kEpsilon);
        f16vec2 gb = gba.xy / f16vec2(a);
        acc.y = float16_t((1.0 - t) * float(gb.x) + float(acc.y));
        acc.z = float16_t(t * float(gb.y) + float(acc.z));
        acc.w = gba.z + acc.w;
        t += 0.333333343;                                                  // 0x3FD5555560000000
    }

    float16_t w = float16_t(float(acc.w) * 0.142857149);                   // 0x3FC24924A0000000
    f16vec3 rgb = acc.xyz * f16vec3(0.5hf, 0.333251953125hf, 0.5hf);       // 0xH3800, 0xH3555, 0xH3800
    f16vec4 result = f16vec4(rgb, w);
    if (premultiply)
    {
        f16vec3 q = f16vec3(result.x, result.y, result.w) * f16vec3(w);
        result = f16vec4(q.x, q.y, result.z, q.z);
    }
    return result;
}

#endif
