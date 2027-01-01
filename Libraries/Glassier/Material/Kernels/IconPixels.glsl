// What the kernels of the icon painter (Icon/IconPainter.cpp) share: an image is its rows of premultiplied encoded sRGB pixels, four halves
// in two words, and the numbers of every step lie in one list of four-float rows.

float Unit(float x) { return clamp(x, 0.0, 1.0); }

//@own: a pixel's two words
uvec2 Packed(vec4 color) { return uvec2(packHalf2x16(color.rg), packHalf2x16(color.ba)); }

//@own: and back
vec4 Unpacked(uvec2 words) { return vec4(unpackHalf2x16(words.x), unpackHalf2x16(words.y)); }

// The blend modes of a layer and a group, by Core Graphics' numbers: Normal 0, Multiply 1, Screen 2, Overlay 3, Darken 4, Lighten 5,
// SoftLight 8, HardLight 9, PlusDarker 26, PlusLighter 27. Both colours are premultiplied.
//@re D RenderBox blend_mode
vec4 Blended(uint mode, vec4 s, vec4 d)
{
    if (mode == 0u) return s + d * (1.0 - s.a);
    if (mode == 2u) return s + d * (1.0 - s);
    if (mode == 26u || mode == 27u) {
        const float sum = s.a + d.a, a = Unit(sum);
        return vec4(s.rgb + d.rgb + (mode == 26u ? a - sum : 0.0), a);
    }
    vec3 both;
    if (mode == 1u) both = s.rgb * d.rgb;
    else if (mode == 4u) both = min(s.a * d.rgb, d.a * s.rgb);
    else if (mode == 5u) both = max(s.a * d.rgb, d.a * s.rgb);
    else if (mode == 8u) both = 2.0 * d.rgb * s.rgb - (2.0 * s.rgb - s.a) * d.rgb * d.rgb / max(d.a, 0.005);
    else {
        const vec3 dark = 2.0 * s.rgb * d.rgb, light = s.a * d.a - 2.0 * (d.a - d.rgb) * (s.a - s.rgb);
        both = mode == 3u ? mix(dark, light, greaterThan(d.rgb, vec3(0.5 * d.a))) : mix(dark, light, greaterThan(s.rgb, vec3(0.5 * s.a)));
    }
    return vec4(s.rgb * (1.0 - d.a) + d.rgb * (1.0 - s.a) + both, s.a + d.a - s.a * d.a);
}
