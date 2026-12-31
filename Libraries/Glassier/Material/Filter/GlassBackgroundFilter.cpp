#include "Material/Filter/GlassFilters.h"
#include "Material/Filter/SdfBounds.h"

#include <Glassier/Material/ColorMatrix.h>

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

// The background filter's render, instruction for instruction the same on 26A434 and 26B131 apart from the atoms
// (GlassBackgroundRender.md). Same arithmetic, same order, same float and
// double types, same select forms. The debug options (CA_* environment switches) take their defaults here, the
// non-debug path; each place says which.

namespace Glassier::Material::Filter {

namespace {

constexpr double kDoubleMax = std::numeric_limits<double>::max();

//@own: a filter with no key array answers every default (find_named_object_ on no entries)
const KeyValueArray& keys_of(const Filter& filter) {
    static const KeyValueArray none;
    return filter.values != nullptr ? *filter.values : none;
}

//@re D QuartzCore CA::OGL::GlassBackgroundFilter::render
float f(double d) {
    return static_cast<float>(d);
}

// `x > 1 ? 1 : x`, then `x < 0 ? 0 : x`: the select form the compare-and-select instructions give, so a NaN passes.
//@re D QuartzCore CA::OGL::GlassBackgroundFilter::render
float clamp01(float x) {
    const float upper = (x > 1.0f) ? 1.0f : x;
    return (upper < 0.0f) ? 0.0f : upper;
}

// IEEE binary16, round to nearest even: FCVTN's narrowing under the default rounding mode.
//@own: IEEE 754 binary32 to binary16, round to nearest even (what FCVTN does under the default FPCR)
std::uint16_t half_bits(float value) {
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    const std::uint32_t sign = (bits >> 16) & 0x8000u;
    const std::uint32_t magnitude = bits & 0x7FFFFFFFu;
    if (magnitude >= 0x7F800000u) {
        // Infinity, or a NaN made quiet.
        return static_cast<std::uint16_t>(sign | 0x7C00u | (magnitude > 0x7F800000u ? 0x0200u : 0u));
    }
    if (magnitude >= 0x477FF000u) {
        // Rounds to 65520 or past: infinity.
        return static_cast<std::uint16_t>(sign | 0x7C00u);
    }
    if (magnitude < 0x38800000u) {
        // Below 2^-14, the smallest normal half: a subnormal, or zero below 2^-25.
        if (magnitude < 0x33000000u) {
            return static_cast<std::uint16_t>(sign);
        }
        const std::uint32_t mantissa = (magnitude & 0x007FFFFFu) | 0x00800000u;
        const std::uint32_t shift = 126u - (magnitude >> 23);   // 14 for 2^-15 .. 24 for 2^-25
        std::uint32_t half = mantissa >> shift;
        const std::uint32_t rest = mantissa & ((1u << shift) - 1u);
        const std::uint32_t midpoint = 1u << (shift - 1u);
        if (rest > midpoint || (rest == midpoint && (half & 1u) != 0)) ++half;
        return static_cast<std::uint16_t>(sign | half);
    }
    // A normal half: rebias the exponent (127 -> 15) and round the 13 dropped bits to nearest even; a carry out of
    // the mantissa moves the exponent up, as it should.
    std::uint32_t half = (magnitude - 0x38000000u) >> 13;
    const std::uint32_t rest = magnitude & 0x1FFFu;
    if (rest > 0x1000u || (rest == 0x1000u && (half & 1u) != 0)) ++half;
    return static_cast<std::uint16_t>(sign | half);
}

// The packing of a colour matrix's row into a kernel `half4`: the red, green and blue coefficients and the bias; the
// alpha column is not passed.
//@re D QuartzCore CA::OGL::GlassBackgroundFilter::render
Half4 half_row(const ColorMatrix& matrix, int row) {
    return Half4 {half_bits(matrix.m[5 * row]), half_bits(matrix.m[5 * row + 1]), half_bits(matrix.m[5 * row + 2]),
                  half_bits(matrix.m[5 * row + 4])};
}

// A rectangle as origin and size, and the three operations render's draw-bounds code inlines five times.
struct Box {
    double x, y, w, h;
};

// The rectangle moved by `e` and shrunk by twice that (grown, for a negative `e`); a rectangle with an infinite side,
// or one with no positive side, is left alone, and a result with no positive side collapses to empty.
//@re D QuartzCore CA::OGL::GlassBackgroundFilter::render
Box inset(const Box& b, double e) {
    const double widest = (b.w > b.h) ? b.w : b.h;
    if (!(widest < kDoubleMax)) {
        return b;
    }
    const double narrowest = (b.w < b.h) ? b.w : b.h;
    if (!(narrowest > 0.0)) {
        return b;
    }
    Box r;
    r.x = b.x + e;
    r.y = b.y + e;
    const double twice = e * -2.0;
    const double w2 = twice + b.w;
    const double h2 = twice + b.h;
    const double smallest = std::fmin(w2, h2);
    const bool positive = !(0.0 >= smallest);
    r.w = positive ? w2 : 0.0;
    r.h = positive ? h2 : 0.0;
    return r;
}

//@re D QuartzCore CA::OGL::GlassBackgroundFilter::render
bool empty(const Box& b) {
    return (b.w <= 0.0) || (b.h <= 0.0);
}

// The bounding box of two rectangles, an empty one not counting.
//@re D QuartzCore CA::OGL::GlassBackgroundFilter::render
Box merge(const Box& a, const Box& b) {
    if (!empty(a)) {
        if (!empty(b)) {
            Box r;
            const double far_ax = a.x + a.w, far_ay = a.y + a.h;
            const double far_bx = b.x + b.w, far_by = b.y + b.h;
            r.x = std::fmin(a.x, b.x);
            r.y = std::fmin(a.y, b.y);
            r.w = std::fmax(far_ax, far_bx) - r.x;
            r.h = std::fmax(far_ay, far_by) - r.y;
            return r;
        }
        return a;
    }
    if (!empty(b)) {
        return b;
    }
    return a;
}

} // namespace

// Apple's first returns 2.8 when the debug option CA_DEFAULT_GAUSSIAN_EXPANSION is set; off by default, so absent.
//@re D QuartzCore __ZN2CA3OGL25gaussian_expansion_factorEd
double gaussian_expansion_factor(double a1) {
    if (a1 >= 0.505) {
        return std::fma(a1, 0.10101010101010102, 1.598989898989899);
    }
    if (!(a1 <= 0.005)) {
        double v1 = a1 + -0.005;
        v1 = (v1 < 0.0) ? 0.0 : v1;
        const double l = std::log(v1 + v1);
        const double r = std::fma(l, 0.3, 1.65);
        const bool finite = std::fabs(l) < std::numeric_limits<double>::infinity();
        return finite ? ((r < 0.0) ? 0.0 : r) : 0.0;
    }
    return 0.0;
}

//@re D QuartzCore CA::OGL::GlassBackgroundFilter::render
void GlassBackgroundFilter::render(const Filter* a2, const Layer* a3, GlassDrawContext& a4, float a5, Surface** a6,
                                   float* a7, const Layer* a8, const ColorMatrix* a9) const {
    (void)a9;
    Surface* v10 = a6[0];
    if (v10 == nullptr) {
        return;
    }
    Surface* v11 = a6[1];
    if (a8 == nullptr && v11 == nullptr) {
        return;
    }

    const float scale_x = a7[0];
    const float v16 = a7[1];
    const KeyValueArray& v17 = keys_of(*a2);
    Rect draw_bounds = a3->bounds;
    const Layer* v19 = (a8 != nullptr) ? a8->sdf_layer : nullptr;
    if (v11 == nullptr && v19 == nullptr) {
        return;
    }

    const Transform& v20 = *a4.gstate->transform;

    // The largest scale the transform applies.
    double v21;
    double v22;
    if ((v20.flags & Transform::kMatrix) != 0) {
        double l0 = v20.m[4] * v20.m[4];
        double l1 = v20.m[0] * v20.m[0];
        l0 = std::fma(v20.m[5], v20.m[5], l0);
        l1 = std::fma(v20.m[1], v20.m[1], l1);
        const double w = v20.m[15];
        if (w != 1.0) {
            const double k = 1.0 / (w * w);
            l0 = l0 * k;
            l1 = l1 * k;
        }
        const bool changed = (l1 != 1.0) || (l0 != 1.0);
        const double root1 = std::sqrt(l1);
        const double root0 = std::sqrt(l0);
        v22 = changed ? root0 : l0;
        v21 = changed ? root1 : l1;
    } else {
        v21 = v20.scale;
        v22 = v21;
    }
    const double v30 = (v21 > v22) ? v21 : v22;

    const float v32 = a4.has_display ? a4.display_headroom : 1.0f;

    if (a4.render_target == v10) {
        a4.draw_state.vertex_shader = kVertexShaderSourceQuad;
    } else {
        a4.bind_surface(v10, 0, 0, 0, 0.0f);
    }

    const double transform_m4 = v20.m[4], transform_m5 = v20.m[5];
    const double transform_m0 = v20.m[0], transform_m1 = v20.m[1];
    const std::int32_t surface_w = v10->width, surface_h = v10->height;

    const Vec2<double> shadow_key = v17.get_vec2_key("inputShadowOffset", Vec2<double> {0.0, 10.0});

    // The shadow's offset and the ring shadow's offset, in the kernel's texture space.
    Float2 v379;   // the shadow offset the kernel reads
    Float2 v52;    // the ring shadow offset
    if (v19 != nullptr) {
        const float sx = f(shadow_key.x);
        const float sy = f(shadow_key.y);
        const float negative_sx = -sx;
        const float negative_sy = -sy;

        const float t[4] = {f(v20.m[0]), f(v20.m[1]), f(v20.m[4]), f(v20.m[5])};
        const float l[4] = {f(v19->transform.m[0]), f(v19->transform.m[1]), f(v19->transform.m[4]),
                            f(v19->transform.m[5])};
        bool differ = false;
        for (int i = 0; i < 4; ++i) {
            if (!(t[i] == l[i])) {
                differ = true;
            }
        }

        // The layer's 2x2 is (l0 l1 / l4 l5); the lanes the inverse is built from.
        const float l5 = l[3], l0 = l[0], l4 = l[2], l1 = l[1];
        const float t0 = t[0], t1 = t[1], t4 = t[2], t5 = t[3];
        const float determinant = (l5 * l0) - (l4 * l1);
        const float inverse = 1.0f / determinant;
        if (differ) {
            const float p[4] = {l4 * inverse, l1 * inverse, l4 * inverse, l1 * inverse};
            const float q[4] = {l5 * inverse, l0 * inverse, l5 * inverse, l0 * inverse};
            const float reversed[4] = {t1, t0, t5, t4};
            const float forward[4] = {t0, t1, t4, t5};
            float r[4];
            for (int i = 0; i < 4; ++i) {
                r[i] = std::fmaf(forward[i], q[i], -(p[i] * reversed[i]));
            }
            v379.x = std::fmaf(r[2], negative_sy, -(r[0] * sx));
            v379.y = std::fmaf(r[3], negative_sy, -(r[1] * sx));
        } else {
            v379.x = negative_sx;
            v379.y = negative_sy;
        }

        const float ring_key = -f(v17.get_float_key("inputRingShadowOffset", 0.0));
        if (differ) {
            const float u0 = std::fmaf(-t5, l4 * inverse, (l5 * inverse) * t4);
            const float u1 = std::fmaf(-t4, l1 * inverse, (l0 * inverse) * t5);
            v52.x = u0 * ring_key;
            v52.y = u1 * ring_key;
        } else {
            v52.x = 0.0f;
            v52.y = ring_key;
        }
    } else {
        const float t0 = f(transform_m0), t1 = f(transform_m1), t4 = f(transform_m4), t5 = f(transform_m5);
        const double x = shadow_key.x;
        const double y = shadow_key.y;
        const double r0 = std::fma(static_cast<double>(t4), y, x * static_cast<double>(t0));
        const double r1 = std::fma(static_cast<double>(t1), x, y * static_cast<double>(t5));
        const float size_x = static_cast<float>(v11->width);
        const float size_y = static_cast<float>(v11->height);
        const float negative_scale = -v16;
        v379.x = (f(r0) * negative_scale) / size_x;
        v379.y = (f(r1) * negative_scale) / size_y;
        const float ring_key = f(v17.get_float_key("inputRingShadowOffset", 0.0));
        const float ring_scale = -(v16 * ring_key);
        v52.x = (t4 * ring_scale) / size_x;
        v52.y = (t5 * ring_scale) / size_y;
    }

    float face_fill[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    v17.get_float_color_key("inputFaceColorMatrixFillColor", face_fill);
    ColorMatrix face_matrix;
    {
        const float v61 = f(v17.get_float_key("inputFaceColorMatrixWhite", 1.0));
        const float v62 = f(v17.get_float_key("inputFaceColorMatrixBlack", 0.0));
        const float v63 = f(v17.get_float_key("inputFaceColorMatrixSaturation", 1.0));
        face_matrix.set_ycc_composite(v61, v62, v63, face_fill);
    }

    float bleed_fill[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    v17.get_float_color_key("inputBleedColorMatrixFillColor", bleed_fill);
    ColorMatrix bleed_matrix;
    {
        const float v64 = f(v17.get_float_key("inputBleedColorMatrixWhite", 1.0));
        const float v65 = f(v17.get_float_key("inputBleedColorMatrixBlack", 0.0));
        const float v66 = f(v17.get_float_key("inputBleedColorMatrixSaturation", 1.0));
        bleed_matrix.set_ycc_composite(v64, v65, v66, bleed_fill);
    }

    float shadow_fill[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    v17.get_float_color_key("inputShadowColorMatrixFillColor", shadow_fill);

    // The share of the display's headroom the filter's own ceiling leaves: the face of an SDR display, 0, up to an
    // HDR one, 1.
    const float v67 = f(v17.get_float_key("inputMaxHeadroom", 1.2));
    float v68 = 1.0f;
    if (v67 > 1.00000012f) {
        const float v69 = (v32 > v67) ? v67 : v32;
        const float v70 = v69 + -1.0f;
        const float v72 = (v69 < 1.0f) ? 0.0f : v70;
        v68 = v72 / (v67 + -1.0f);
    }
    const float v73 = f(v17.get_float_key("inputSDRShadowOpacity", 0.0));
    if (v73 > 0.0f) {
        shadow_fill[3] = std::fmaf(-v68, v73, v73) + shadow_fill[3];
    }
    ColorMatrix shadow_matrix;
    {
        const float v74 = f(v17.get_float_key("inputShadowColorMatrixWhite", 1.0));
        const float v75 = f(v17.get_float_key("inputShadowColorMatrixBlack", 0.0));
        const float v76 = f(v17.get_float_key("inputShadowColorMatrixSaturation", 1.0));
        shadow_matrix.set_ycc_composite(v74, v75, v76, shadow_fill);
    }

    Buffer* v77 = a4.create_buffer(28, 16);
    if (v77 == nullptr) {
        return;
    }
    auto* ext = static_cast<GlassBackgroundUniformsExt*>(v77->data);

    const double v367 = v17.get_float_key("inputInnerRefractionAmount", -150.0);
    const double v381 = v17.get_float_key("inputInnerRefractionHeight", 60.0);
    const double v365 = v17.get_float_key("inputOuterRefractionAmount", 100.0);
    const double v341 = v17.get_float_key("inputOuterRefractionHeight", 50.0);
    const double v354 = v17.get_float_key("inputRefractionDistance0", -11.0);
    const double v352 = v17.get_float_key("inputRefractionDistance1", -3.0);
    const double v390 = v17.get_float_key("inputBlurRadius", 30.0);
    const double bleed_blur_radius = get_glass_filter_bleed_blur_radius(v17);
    const float blur_radius_f = f(v390);
    const float bleed_blur_radius_f = f(bleed_blur_radius);
    const double v350 = v17.get_float_key("inputBleedAmount", 400.0);
    const double v335 = v17.get_float_key("inputBleedHeight", 500.0);
    const double v349 = v17.get_float_key("inputShadowAmount", 200.0);
    const double v331 = v17.get_float_key("inputShadowHeight", 250.0);
    const double shadow_blur_radius = get_glass_filter_shadow_blur_radius(v17);
    const double v330 = v17.get_float_key("inputShadowRadius", 25.0);
    const double v348 = v17.get_float_key("inputRingShadowStrokeWidth", 0.0);
    const double v347 = v17.get_float_key("inputRingShadowBlurRadius", 0.0);
    const float v81 = f(v17.get_float_key("inputRingShadowOpacity", 0.0));
    const double v346 = v17.get_float_key("inputRingShadowMask", 1.0);
    const float v82 = f(v17.get_float_key("inputBlurOpacity0", 1.0));
    const float v83 = f(v17.get_float_key("inputBlurOpacity1", 0.1));
    const float v84 = f(v17.get_float_key("inputBlurOpacity2", 0.1));
    const float v85 = f(v17.get_float_key("inputBlurOpacity3", 0.4));

    bool v86;
    if (blur_radius_f == 0.0f) {
        v86 = false;
    } else {
        v86 = (v82 != v83) || (v83 != v84) || (v84 != v85);
    }

    const double v340 = v17.get_float_key("inputBlurDistance0", -450.0);
    const double v339 = v17.get_float_key("inputBlurDistance1", -3.0);
    const double v338 = v17.get_float_key("inputBlurDistance2", -0.0);
    const double v337 = v17.get_float_key("inputBlurDistance3", 0.0);
    const double v336 = v17.get_float_key("inputBleedDistance0", -400.0);
    const double v333 = v17.get_float_key("inputBleedDistance1", -42.0);
    const double v369 = v17.get_float_key("inputBleedOpacity", 0.2);
    const double v88 = v17.get_float_key("inputFaceOpacity", 1.0);
    const float bleed_opacity_f = f(v369);
    const float face_opacity_f = f(v88);
    const int int_key = v17.get_int_key("inputBleedDarkenBlend", 0);
    const int v92 = (int_key != 0) ? 1 : -1;
    const float v314 = (int_key != 0) ? 0.0f : 1.0f;
    const double v328 = v17.get_float_key("inputShadowDistanceOffset", -50.0);
    const float v94 = f(v17.get_float_key("inputShadowOpacity", 1.0));
    const double v327 = v17.get_float_key("inputRefractionOpacity", 0.75);
    const double shadow_vibrancy_contribution = get_glass_filter_shadow_vibrancy_contribution(v17);

    const double v310 = v17.get_float_key("inputKeyFillHighlightHeight", 0.0);
    const double v104 = v17.get_float_key("inputKeyFillHighlightAngle", 0.0);
    const double sin_angle = std::sin(v104);
    const double cos_angle = std::cos(v104);
    const float v105 = f(v17.get_float_key("inputKeyFillHighlightSpread", 0.0));
    const float v106 = f(v17.get_float_key("inputKeyFillHighlightSpreadSDR", static_cast<double>(v105)));
    const float v329 = std::cos(std::fmaf(v105 - v106, v68, v106));
    const double v361 = v17.get_float_key("inputKeyFillHighlightAmount", 0.0);
    const double v308 = v17.get_float_key("inputKeyFillHighlightEffectOffset", 0.0);
    const double v307 = v17.get_float_key("inputKeyFillHighlightColorBias", 0.0);
    const double fill_radius = get_glass_filter_fill_radius(v17);
    const double v370 = v17.get_float_key("inputBlurFillLightenOpacity", 0.0);
    const double v107 = v17.get_float_key("inputBlurFillDarkenOpacity", 0.0);
    const float fill_lighten_f = f(v370);
    const float fill_darken_f = f(v107);
    const float fill_normal_f = f(v17.get_float_key("inputBlurFillNormalOpacity", 0.0));

    // The opacities, clamped to [0, 1].
    const float v118 = clamp01(v94);
    const float v371 = clamp01(v81);
    const float v122 = clamp01(fill_normal_f);
    float v121x = clamp01(fill_lighten_f);
    float v121y = clamp01(fill_darken_f);
    const float sum = v121x + v121y;
    if (sum > 1.0f) {
        v121x = v121x / sum;
        v121y = v121y / sum;
    }
    const float v128x = (bleed_opacity_f > 1.0f) ? 1.0f : bleed_opacity_f;
    const float v128y = (face_opacity_f > 1.0f) ? 1.0f : face_opacity_f;
    const float bleed_opacity_clamped = (v128x < 0.0f) ? 0.0f : v128x;
    const float face_opacity_clamped = (v128y < 0.0f) ? 0.0f : v128y;

    bool blur_fill_enabled = true;
    if (!(v122 > 0.0f)) {
        if (!(v121y > 0.0f)) {
            blur_fill_enabled = v121x > 0.0f;
        }
    }
    ext->blur_fill_enabled = blur_fill_enabled;

    const double v131 = v17.get_float_key("inputAberrationAmount", 0.0);
    ext->inv_aberration_height = f(1.0 / v17.get_float_key("inputAberrationHeight", 20.0));
    ext->aberration_offset = f(v17.get_float_key("inputAberrationOffset", 0.0));
    const float aberration_angle = f(v17.get_float_key("inputAberrationAngle", 0.0));
    const float aberration_sin = std::sin(aberration_angle);
    const float aberration_cos = std::cos(aberration_angle);
    const int v135 = v17.get_int_key("inputSDRHoldingToneEnabled", 0);
    const float v136 = f(v17.get_float_key("inputSDRGradientDistance0", -2.5));
    const float v137 = f(v17.get_float_key("inputSDRGradientDistance1", -1.5) - static_cast<double>(v136));
    const float v138 = std::fabs(v137);
    const float v139 = 1.0f / v137;
    const float v312 = (v138 < 1.0e-4f) ? 10000.0f : v139;
    ext->sdr_white_value = f(v17.get_float_key("inputSDRHoldingToneWhite", 0.97));
    const float v311 = (v135 == 0) ? 0.0f : 1.0f - v68;
    const float v142 = f(v17.get_float_key("inputClamp", 0.0));
    // `debug_options().vibrant_clamp_limit` (the word at dword_1ED92C3B0, CA_VIBRANT_CLAMP_LIMIT) replaces
    // the key when it is non-zero; it is 0 by default, so the key is used. The word was not re-read on 26B131.
    ext->clamp_limit = std::pow(v142, 1.0f / a4.gamma);
    const int v152 = v17.get_int_key("inputClampPreserveHue", 0);
    // `debug_options().clamp_preserve_hue` (CA_CLAMP_PRESERVE_HUE) forces 1; off by default.
    const float v153 = static_cast<float>(v152);
    ext->preserve_hue = v153 != 0.0f;

    const float v158 = f(v17.get_float_key("inputFaceColorMatrixMaxLuma", 1.0));
    float max_luma = f(v17.get_float_key("inputFaceColorMatrixMaxLumaSDR", static_cast<double>(v158)));
    max_luma = std::fmaf(v158 - max_luma, v68, max_luma);
    const float max_luma_clamped = (max_luma <= 1.0f) ? ((max_luma < 0.0f) ? 0.0f : max_luma) : 1.0f;
    ext->face_color_matrix_max_luma_complement = 1.0f - max_luma_clamped;

    const float key_fill_height_f = f(v310);
    const float key_fill_offset_f = f(v308);
    const float key_fill_bias_f = f(v307);
    const bool negative_offset = key_fill_offset_f < 0.0f;
    const double stroke = static_cast<double>(std::fabs(key_fill_height_f + key_fill_offset_f));
    ext->stroke_mode = (stroke < 0.001) ? negative_offset : false;
    ext->highlight_extension = negative_offset;
    ext->wants_highlight_bias_correction = key_fill_bias_f != 0.0f;

    a4.set_data_buffer(v77);

    // The kernel variant: E, R and C bits over the base id.
    const float shadow_vibrancy_f = f(shadow_vibrancy_contribution);
    const float aberration_amount_f = f(v131);
    bool variant_e = bleed_opacity_clamped != 0.0f;
    if (aberration_amount_f != 0.0f) {
        variant_e = true;
    }
    if (shadow_vibrancy_f != 0.0f) {
        variant_e = true;
    }
    const float inner_amount_f = f(v367);
    const float outer_amount_f = f(v365);
    bool refraction_changes = outer_amount_f != 0.0f;
    if (inner_amount_f != 0.0f) {
        refraction_changes = true;
    }
    const bool variant_r = refraction_changes || v86;
    std::uint8_t variant_c;
    if (v371 == 0.0f) {
        variant_c = kShaderGlassBackgroundVariantC;
        if (!ext->blur_fill_enabled) {
            variant_c = (key_fill_height_f == 0.0f) ? 0 : kShaderGlassBackgroundVariantC;
        }
    } else {
        variant_c = kShaderGlassBackgroundVariantC;
    }
    const std::uint8_t variant = static_cast<std::uint8_t>(
        ((variant_r ? kShaderGlassBackgroundVariantR : 0) | (variant_e ? kShaderGlassBackgroundVariantE : 0)) +
        variant_c);

    // The kernel's constants. v305 is the factor the three radii are scaled by.
    const float v305 = (scale_x * 1.6f) * f(v30);
    const float t0 = f(transform_m0), t1 = f(transform_m1), t4 = f(transform_m4), t5 = f(transform_m5);
    const float scaled[4] = {t0 * scale_x, t4 * scale_x, t1 * scale_x, t5 * scale_x};
    const float divisor[4] = {static_cast<float>(surface_w), static_cast<float>(surface_w),
                              static_cast<float>(surface_h), static_cast<float>(surface_h)};
    const float other[4] = {t1, t5, t0, t4};

    GlassBackgroundUniforms u;
    {
        float lanes[4];
        for (int i = 0; i < 4; ++i) {
            lanes[i] = std::fmaf(0.0f, other[i], scaled[i] / divisor[i]);
        }
        u.displacement_mat = {lanes[0], lanes[1], lanes[2], lanes[3]};
    }
    u.inner_refraction_amount = inner_amount_f;
    u.inner_refraction_inv_height = f(1.0 / v381);
    u.outer_refraction_amount = outer_amount_f;
    u.outer_refraction_inv_height = f(1.0 / v341);
    u.refraction_threshold0 = f(v354);
    u.refraction_threshold1 = f(v352);
    u.blur_radius = blur_radius_f * v305;
    u.edge_bleed_blur_radius = bleed_blur_radius_f * v305;
    u.edge_bleed_amount = f(v350);
    u.edge_bleed_inv_height = f(1.0 / v335);
    u.shadow_amount = f(v349);
    u.shadow_inv_height = f(1.0 / v331);
    u.shadow_offset = v379;
    u.shadow_blur_radius = v305 * f(shadow_blur_radius);
    u.shadow_inv_radius = f(1.0 / v330);
    u.face_cm0 = half_row(face_matrix, 0);
    u.face_cm1 = half_row(face_matrix, 1);
    u.face_cm2 = half_row(face_matrix, 2);
    u.bleed_cm0 = half_row(bleed_matrix, 0);
    u.bleed_cm1 = half_row(bleed_matrix, 1);
    u.bleed_cm2 = half_row(bleed_matrix, 2);
    u.shadow_cm0 = half_row(shadow_matrix, 0);
    u.shadow_cm1 = half_row(shadow_matrix, 1);
    u.shadow_cm2 = half_row(shadow_matrix, 2);
    u.shadow_contribution = shadow_vibrancy_f;
    u.shadow_face_opacity = shadow_fill[3];
    u.blur_alpha0 = v82;
    u.blur_alpha1 = v82 - v83;
    u.blur_alpha2 = v83 - v84;
    u.blur_alpha3 = v84 - v85;
    u.blur_dist0 = f(v340);
    u.blur_dist1 = f(v339);
    u.blur_dist2 = f(v338);
    u.blur_dist3 = f(v337);
    u.edge_bleed_dist0 = f(v336);
    u.edge_bleed_dist1 = f(v333);
    u.edge_bleed_opacity = bleed_opacity_clamped;
    u.face_opacity = face_opacity_clamped;
    u.bleed_darken = {static_cast<float>(v92), v314};
    u.shadow_dist_offset = f(v328);
    u.shadow_opacity = v118;
    u.refraction_opacity = f(v327);
    u.holding_tone_opacity = v311;
    u.sdr_shadow_dist0 = v136;
    u.sdr_shadow_inv = v312;
    u.ring_shadow_offset = v52;
    u.ring_shadow_stroke_width = f(v348);
    u.ring_shadow_radius = f(v347);
    u.ring_shadow_opacity = v371;
    u.ring_shadow_mask = f(v346);
    u.key_fill_highlight_dir = {f(sin_angle), -f(cos_angle)};
    u.key_fill_highlight_height = key_fill_height_f;
    u.key_fill_highlight_spread = v329;
    u.key_fill_highlight_amount = f((1.0 / v361) + -2.0);
    u.key_fill_highlight_effect_offset = key_fill_offset_f;
    u.key_fill_highlight_color_bias = key_fill_bias_f;
    u.blur_fill_blur_radius = v305 * f(fill_radius);
    u.blur_fill_lighten_opacity = v121x;
    u.blur_fill_darken_opacity = v121y;
    u.blur_fill_normal_opacity = v122;
    u.aberration_amount = aberration_amount_f;
    u.aberration_dir = {aberration_cos, aberration_sin};

    if (v19 != nullptr) {
        a4.draw_state.fragment_shader = static_cast<std::uint8_t>(kShaderGlassBackgroundSdf + variant);
        a4.glass_background_uniforms = u;

        const double v208 = v17.get_float_key("inputShadowRadius", 25.0);
        const float shadow_radius_twice = f(v208 + v208);
        const double v209_key = v17.get_float_key("inputRingShadowMask", 1.0);
        float ring_expansion;
        Float2 ring_offset = v52;
        if (v209_key >= 1.0) {
            ring_offset = {0.0f, 0.0f};
            ring_expansion = 0.0f;
        } else {
            const double v209 = (v209_key > 0.0) ? 0.0 : v209_key;
            const double v210 = 1.0 - v209;
            const double v211 = v17.get_float_key("inputRingShadowBlurRadius", 0.0);
            const double v212 = v17.get_float_key("inputRingShadowOpacity", 0.0);
            const double v213 = gaussian_expansion_factor(v212 * v210);
            ring_expansion = f((v211 * 1.4142271248762552) * v213);
        }
        emit_sdf_bounds(a4, v19, v10, false, -(f(v30) * key_fill_offset_f), scale_x, shadow_radius_twice, -v379.x,
                        -v379.y, ring_expansion, -ring_offset.x, -ring_offset.y);
    } else {
        a4.draw_state.fragment_shader = static_cast<std::uint8_t>(kShaderGlassBackground + variant);
        a4.glass_background_uniforms = u;
        a4.bind_surface(v11, 1, 1, 1, 0.0f);

        const std::int32_t dest_x = v10->origin_x, dest_y = v10->origin_y;
        const std::int32_t sample_x = v11->origin_x, sample_y = v11->origin_y;

        const Box original {draw_bounds.x, draw_bounds.y, draw_bounds.w, draw_bounds.h};
        const double v219 = v17.get_float_key("inputKeyFillHighlightEffectOffset", 0.0);

        // The bounds the quads cover: the layer's, grown to take in the same rectangle moved in by the key-fill
        // effect offset, the shadow's and the ring shadow's.
        Box current = merge(original, inset(original, v219));

        {
            const Vec2<double> shadow_vec = v17.get_vec2_key("inputShadowOffset", Vec2<double> {0.0, 10.0});
            const double v237 = v17.get_float_key("inputShadowRadius", 25.0);
            const double v238 = v17.get_float_key("inputShadowOpacity", 1.0);
            const double v239 = gaussian_expansion_factor(v238);
            Box shadow = inset(original, -(v237 * v239));
            shadow.x = shadow.x + shadow_vec.x;
            shadow.y = shadow.y + shadow_vec.y;
            current = merge(current, shadow);
        }

        const double v254 = v17.get_float_key("inputRingShadowMask", 1.0);
        if (!(v254 >= 1.0)) {
            const double v254_clamped = (v254 > 0.0) ? 0.0 : v254;
            const double v255 = 1.0 - v254_clamped;
            const double v256 = v17.get_float_key("inputRingShadowBlurRadius", 0.0);
            const double v257 = v17.get_float_key("inputRingShadowOpacity", 0.0);
            const double v259 = gaussian_expansion_factor(v257 * v255);
            const double v260 = v17.get_float_key("inputRingShadowOffset", 0.0);
            Box ring = inset(original, (v256 * -1.4142271248762552) * v259);
            ring.y = ring.y + v260;
            current = merge(current, ring);
        }

        draw_bounds = Rect {current.x, current.y, current.w, current.h};
        draw_bounds.apply_transform(*a4.gstate->transform);

        const double v274 = 1.0 / static_cast<double>(a5 / scale_x);
        const double v275 = draw_bounds.x * v274;
        const double v276 = draw_bounds.y * v274;
        const double v277 = draw_bounds.w * v274;
        const double v278 = draw_bounds.h * v274;
        const float quad_x0 = f(draw_bounds.x);
        const float quad_y0 = f(draw_bounds.y);
        const float quad_x1 = f(draw_bounds.w + draw_bounds.x);
        const float quad_y1 = f(draw_bounds.h + draw_bounds.y);
        const double v283 = v275 - static_cast<double>(dest_x);
        const float s0 = f(v283);
        const double v285 = v276 - static_cast<double>(dest_y);
        const float t0_ = f(v285);
        const float s1 = f(v277 + v283);
        const float t1_ = f(v278 + v285);
        const double ratio = static_cast<double>(v16 / scale_x);
        const float u0 = f(std::fma(v275, ratio, -static_cast<double>(sample_x)));
        const float v0 = f(std::fma(v276, ratio, -static_cast<double>(sample_y)));
        const float u1 = f(std::fma(v277 + v275, ratio, -static_cast<double>(sample_x)));
        const float v1 = f(std::fma(v278 + v276, ratio, -static_cast<double>(sample_y)));

        ClippedArray quads;
        quads.context = &a4;
        quads.clip = a4.gstate->clip;
        quads.flags = 0x100;   // WORD4(v418) = 256: the walk flushes the array as it ends
        a4.clipped_array_start(quads);
        Bounds rect;
        while (a4.clipped_array_next_rect(quads, rect)) {
            const std::size_t needed = (a4.array.indexed != 0) ? 6 : 4;
            if (a4.array.vertex_count + 4 > a4.array.vertex_capacity ||
                (a4.array.index_capacity != 0 && a4.array.index_count + needed > a4.array.index_capacity)) {
                a4.array.dirty = static_cast<std::uint16_t>(a4.array.dirty | ArrayState::kFlushed);
                a4.array_flush();
                a4.array.vertex_count = 0;
                a4.array.index_cursor = a4.array.index_storage;
                a4.array.index_count = 0;
                a4.array.index_capacity = ArrayState::kIndexCapacityAfterFlush;
            }
            a4.array_rect(quad_x0, quad_y0, quad_x1, quad_y1);
            Vertex* v = a4.array.vertices + a4.array.vertex_count - 4;
            v[0].s0 = s0;
            v[0].t0 = t0_;
            v[1].s0 = s1;
            v[1].t0 = t0_;
            v[2].s0 = s1;
            v[2].t0 = t1_;
            v[3].s0 = s0;
            v[3].t0 = t1_;
            v[0].s1 = u0;
            v[0].t1 = v0;
            v[1].s1 = u1;
            v[1].t1 = v0;
            v[2].s1 = u1;
            v[2].t1 = v1;
            v[3].s1 = u0;
            v[3].t1 = v1;
        }
        a4.unbind_surface(v11, 1);
    }

    a4.set_data_buffer(nullptr);
    a4.finalize_buffer(v77);
    if (a4.render_target != v10) {
        a4.unbind_surface(v10, 0);
    }
    a4.draw_state.fragment_shader = 0;
    a4.draw_state.state_13 = 0;
}

} // namespace Glassier::Material::Filter
