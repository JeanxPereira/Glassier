#include "Render/Primitives.h"

#include <Glassier/Render/Downsample.h>

#include "Render/Shadow.h"

#include "Material/Filter/SdfBounds.h"
#include <Glassier/Render/Context.h>
#include "Render/Emitters.h"
#include <Glassier/Render/Frame.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <cstring>
#include <stdexcept>

// Read from 26B131: fill_round_rect (0x18e012218, re fn), render_solid_background (0x18de2ecf8, re fn and asm),
// fill_round_rect_tex (NinePartRect26B131.md), ContentsGeometry's constructor (ContentsGeometry26B131.md; the
// rounded-image radius through C's inverse read at 0x18de31858..0x18de31958).

namespace Glassier::Render {

namespace {

constexpr std::uint64_t kColorOne = 0x3C003C003C003C00ull;
constexpr std::uint16_t kHalfOne = 0x3C00;

//@re D QuartzCore __ZN2CA3OGL15fill_round_rectERNS0_7ContextERKNS0_9RectStateENS_4Vec2IdEEjj
std::uint16_t HalfOf(float value) {
    std::uint32_t f;
    std::memcpy(&f, &value, 4);
    const std::uint32_t sign = (f >> 16) & 0x8000u, magnitude = f & 0x7FFFFFFFu;
    if (magnitude >= 0x477FF000u) return static_cast<std::uint16_t>(sign | 0x7C00u);
    if (magnitude < 0x38800000u) {
        if (magnitude < 0x33000000u) return static_cast<std::uint16_t>(sign);
        const std::uint32_t mantissa = (magnitude & 0x7FFFFFu) | 0x800000u;
        const int shift = 126 - static_cast<int>(magnitude >> 23);
        const std::uint32_t kept = mantissa >> shift, rest = mantissa & ((1u << shift) - 1u), half = 1u << (shift - 1);
        return static_cast<std::uint16_t>(sign | (kept + ((rest > half || (rest == half && (kept & 1u))) ? 1u : 0u)));
    }
    const std::uint32_t biased = magnitude - 0x38000000u, kept = biased >> 13, rest = biased & 0x1FFFu;
    return static_cast<std::uint16_t>(sign | (kept + ((rest > 0x1000u || (rest == 0x1000u && (kept & 1u))) ? 1u : 0u)));
}

//@re D QuartzCore __ZN2CA3OGL15fill_round_rectERNS0_7ContextERKNS0_9RectStateENS_4Vec2IdEEjj
float FloatOf(std::uint16_t h) {
    const std::uint32_t exponent = (h >> 10) & 0x1Fu, mantissa = h & 0x3FFu;
    const float value = exponent == 0    ? std::ldexp(static_cast<float>(mantissa), -24)
                        : exponent == 31 ? INFINITY
                                         : std::ldexp(static_cast<float>(mantissa | 0x400u), static_cast<int>(exponent) - 25);
    return (h & 0x8000u) != 0 ? -value : value;
}

// The scale per axis fill_round_rect and fill_round_rect_tex take: with a matrix the lengths of rows 0 and 1 (m0, m1)
// and (m4, m5), squared and over m33 squared when it is not 1, square-rooted unless both are exactly 1; else +128.
//@re D QuartzCore __ZN2CA3OGL15fill_round_rectERNS0_7ContextERKNS0_9RectStateENS_4Vec2IdEEjj
void ScaleOf(const F::Transform& m, double& sx, double& sy) {
    if ((m.flags & F::Transform::kMatrix) == 0) {
        sx = sy = m.scale;
        return;
    }
    double kx = m.m[0] * m.m[0] + m.m[1] * m.m[1], ky = m.m[4] * m.m[4] + m.m[5] * m.m[5];
    if (m.m[15] != 1.0) {
        const double f = 1.0 / (m.m[15] * m.m[15]);
        kx *= f, ky *= f;
    }
    const bool root = kx != 1.0 || ky != 1.0;
    sx = root ? std::sqrt(kx) : kx;
    sy = root ? std::sqrt(ky) : ky;
}

// Both axes' supercircle parameters, narrowed (0x18e01237c..0x18e012398).
//@re D QuartzCore __ZN2CA3OGL15fill_round_rectERNS0_7ContextERKNS0_9RectStateENS_4Vec2IdEEjj
void Parameters(const F::Rect& r, double rx, double ry, float out[2]) {
    out[0] = SupercircleParameter(r.w, rx);
    out[1] = SupercircleParameter(r.h, ry);
}

// The draw's colour, half by half, times the gstate's (render_solid_background's head).
//@re D QuartzCore __ZN2CA3OGL23render_solid_backgroundERNS0_8RendererEPKNS0_5LayerENS0_13ExtendedColorEPNS_6Render7PatternEf
std::uint64_t Times(std::uint64_t a, std::uint64_t b) {
    if (a == kColorOne) return b;
    std::uint64_t out = 0;
    for (int i = 0; i < 4; ++i) {
        const float x = FloatOf(static_cast<std::uint16_t>(a >> (16 * i))), y = FloatOf(static_cast<std::uint16_t>(b >> (16 * i)));
        out |= std::uint64_t {HalfOf(x * y)} << (16 * i);
    }
    return out;
}

//@re D QuartzCore __ZN2CA3OGL23render_solid_backgroundERNS0_8RendererEPKNS0_5LayerENS0_13ExtendedColorEPNS_6Render7PatternEf
std::uint64_t WordOf(const float c[4]) {
    std::uint64_t w = 0;
    for (int i = 0; i < 4; ++i) w |= std::uint64_t {HalfOf(c[i])} << (16 * i);
    return w;
}

} // namespace

// The destination rectangle's integer bounds (floor and ceil, clamped to 0xC1BFFFFFFF000000 / 0x41C0000000000000);
// empty for a zero or NaN size.
//@re D QuartzCore __ZN2CA3OGL23render_solid_backgroundERNS0_8RendererEPKNS0_5LayerENS0_13ExtendedColorEPNS_6Render7PatternEf
F::Bounds IntegerBounds(const F::Rect& r) {
    F::Bounds b;
    if (r.w == 0.0 || r.h == 0.0 || std::isnan(r.w) || std::isnan(r.h)) return b;
    const double lo = std::bit_cast<double>(0xC1BFFFFFFF000000ull), hi = std::bit_cast<double>(0x41C0000000000000ull);
    const auto fx = static_cast<std::int64_t>(std::floor(std::fmax(r.x, lo)));
    const auto fy = static_cast<std::int64_t>(std::floor(std::fmax(r.y, lo)));
    const auto cx = static_cast<std::int64_t>(std::ceil(std::fmin(r.x + r.w, hi)));
    const auto cy = static_cast<std::int64_t>(std::ceil(std::fmin(r.y + r.h, hi)));
    b.x = static_cast<std::int32_t>(fx), b.y = static_cast<std::int32_t>(fy);
    b.w = static_cast<std::int32_t>(cx - fx), b.h = static_cast<std::int32_t>(cy - fy);
    return b;
}

namespace {

// The corner radius Ext+256: the NaN 0x7FE00000 is half the shorter side, any other NaN 0.
//@re D QuartzCore __ZN2CA3OGL23render_solid_backgroundERNS0_8RendererEPKNS0_5LayerENS0_13ExtendedColorEPNS_6Render7PatternEf
double RadiusOf(float radius, const F::Rect& bounds) {
    if (!std::isnan(radius)) return radius;
    if (std::bit_cast<std::uint32_t>(radius) != 0x7FE00000u) return 0.0;
    return std::min(bounds.w, bounds.h) * 0.5;
}

// A full 4x4 of a transform: a matrix as it is, the flag form as its uniform scale (kScale, the device scale's diag(s, s, 1, 1))
// plus the translation (flips and the quarter turn are not composed here).
//@own: the matrix ContentsGeometry's concat_left composes, for the transforms the layer graph gives it
void MatrixOf(const F::Transform& t, double m[16]) {
    if ((t.flags & F::Transform::kMatrix) != 0) {
        std::memcpy(m, t.m, sizeof t.m);
        return;
    }
    if ((t.flags & (F::Transform::kFlipX | F::Transform::kFlipY | F::Transform::kRotate90)) != 0)
        throw std::logic_error("ContentsGeometry: a flag-form transform with a flip or rotation");
    std::fill(m, m + 16, 0.0);
    m[0] = m[5] = (t.flags & F::Transform::kScale) != 0 ? t.scale : 1.0;
    m[10] = m[15] = 1.0;
    m[12] = t.m[12], m[13] = t.m[13];
}

} // namespace

namespace {

// CA::ColorMatrix's predicates over the 20 entries (QuadNode26B131.md, CA::ColorMatrix predicates; the diagonal 0, 6, 12, 18 and
// the offsets 4, 9, 14, 19 as FilterApply26B131.md section 3 names them).
//@re D QuartzCore __ZNK2CA11ColorMatrix11is_diagonalEv
bool MatrixIsDiagonal(const float* m) {
    for (const int k : {1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 13, 14, 15, 16, 17, 19})
        if (m[k] != 0.0f) return false;
    return true;
}

//@re D QuartzCore __ZNK2CA11ColorMatrix17is_alpha_identityEv
bool MatrixIsAlphaIdentity(const float* m) {
    for (const int k : {3, 8, 13, 15, 16, 17, 19})
        if (m[k] != 0.0f) return false;
    return m[18] == 1.0f;
}

//@re D QuartzCore __ZNK2CA11ColorMatrix14is_alpha_scaleEv
bool MatrixIsAlphaScale(const float* m) {
    for (const int k : {3, 8, 13, 15, 16, 17, 19})
        if (m[k] != 0.0f) return false;
    return true;
}

//@re D QuartzCore __ZNK2CA11ColorMatrix18is_opaque_identityEv
bool MatrixIsOpaqueIdentity(const float* m) {
    for (const int k : {3, 8, 13, 15, 16, 17})
        if (m[k] != 0.0f) return false;
    return m[18] + m[19] == 1.0f;
}

} // namespace

// The matrix's function and its arguments at Context+176 as floats (the encoder narrows them to halves at the draw); the floats
// a function's descriptor reads past the ones it packs (Apple's stale bytes, which no function reads) are zero here.
//@re D QuartzCore CA::OGL::color_matrix_function
void ColorMatrixFunction(Frame& frame, const float m[20], bool a3, bool a4, bool unpremultiplied) {
    if (a3)
        throw std::logic_error(
            "NOT VERIFIED: color_matrix_function with a3 (texture functions 4, 23, 24, 25 have no caller read), FilterApply26B131.md section 6.1");
    F::DrawState& d = frame.State();
    float (&slot)[5][20] = frame.FunctionArguments();
    if (MatrixIsDiagonal(m) && m[0] >= 0.0f && m[0] <= 1.0f && m[6] >= 0.0f && m[6] <= 1.0f && m[12] >= 0.0f && m[12] <= 1.0f &&
        m[18] >= 0.0f && m[18] <= 1.0f) {
        d.fragment_shader = 3;
        const float folded[4] = {m[0] * m[18], m[6] * m[18], m[12] * m[18], m[18]};
        d.vertex_word = 0;
        for (int i = 0; i < 4; ++i) d.vertex_word |= std::uint64_t {HalfOf(folded[i])} << (16 * i);
        return;
    }
    std::fill(std::begin(slot[0]), std::end(slot[0]), 0.0f);
    const bool alphaScale = MatrixIsAlphaScale(m);
    if (MatrixIsAlphaIdentity(m) || alphaScale || (a4 && MatrixIsOpaqueIdentity(m))) {
        const float block[9] = {m[0], m[5], m[10], m[1], m[6], m[11], m[2], m[7], m[12]};
        std::copy(std::begin(block), std::end(block), slot[0]);
        if (m[4] == 0.0f && m[9] == 0.0f && m[14] == 0.0f && m[19] == 0.0f && m[18] == 1.0f) {
            d.fragment_shader = 18;
            return;
        }
        slot[0][9] = m[4], slot[0][10] = m[9], slot[0][11] = m[14];
        if (alphaScale) {
            d.vertex_word = 0;
            for (int i = 0; i < 4; ++i) d.vertex_word |= std::uint64_t {HalfOf(m[18])} << (16 * i);
        }
        d.fragment_shader = alphaScale ? 20 : 19;
        return;
    }
    static constexpr int kColumns[20] = {0, 5, 10, 15, 1, 6, 11, 16, 2, 7, 12, 17, 3, 8, 13, 18, 4, 9, 14, 19};
    for (int i = 0; i < 20; ++i) slot[0][i] = m[kColumns[i]];
    d.fragment_shader = unpremultiplied ? 21 : 22;
}

// concat_left(A, C): the point goes through C first, then A (mat4_concat).
//@re D QuartzCore __ZN2CA9Transform11concat_leftERKS0_
F::Transform ConcatLeft(const F::Transform& a, const double c[16]) {
    double am[16];
    MatrixOf(a, am);
    F::Transform out;
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row) {
            double sum = 0.0;
            for (int k = 0; k < 4; ++k) sum += am[k * 4 + row] * c[col * 4 + k];
            out.m[col * 4 + row] = sum;
        }
    const bool translation = c[0] == 1.0 && c[5] == 1.0 && c[1] == 0.0 && c[4] == 0.0 && (a.flags & F::Transform::kMatrix) == 0;
    // A 2-D kind keeps its kind and scale: concat_left adds A's translation through its rows (ContentsGeometry26B131.md).
    out.flags = translation ? a.flags : F::Transform::kMatrix;
    if (!translation) out.scale = 1.0, out.scale_recip = 1.0;
    else out.scale = a.scale, out.scale_recip = a.scale_recip;
    return out;
}

namespace {

// compute_gravity_transform: the translation and scale of a source of size (cw, ch) in the bounds.
//@re D QuartzCore __ZN2CA6Render25compute_gravity_transformEjRKNS_4RectERKNS_4Vec2IdEERS5_S8_
void Gravity(unsigned g, const F::Rect& b, double cw, double ch, double t[2], double s[2]) {
    s[0] = s[1] = 1.0;
    const double cx = std::fma(b.w - cw, 0.5, b.x), cy = std::fma(b.h - ch, 0.5, b.y);
    const unsigned bit = 1u << g;
    if (g >= 9 && g != 10 && g != 11) {
        t[0] = b.x, t[1] = b.y;
        s[0] = b.w == cw ? 1.0 : b.w / cw;
        s[1] = b.h == ch ? 1.0 : b.h / ch;
        return;
    }
    if (g == 10 || g == 11) {
        const double kx = b.w / cw, ky = b.h / ch;
        const double k = g == 10 ? (kx < ky ? kx : ky) : (kx > ky ? kx : ky);
        t[0] = std::fma(b.w - cw * k, 0.5, b.x), t[1] = std::fma(b.h - k * ch, 0.5, b.y);
        s[0] = s[1] = k;
        return;
    }
    // x: centre for 0, 1, 2; left for 3, 5, 7; right for 4, 6, 8. y: (1 << g) & 0x19 centres, & 0x62 the top.
    t[0] = (g <= 2) ? cx : (g == 3 || g == 5 || g == 7) ? b.x : (b.w + b.x) - cw;
    t[1] = (bit & 0x19) != 0 ? cy : (bit & 0x62) != 0 ? (b.h + b.y) - ch : b.y;
}

} // namespace

//@re D QuartzCore __ZN2CA3OGL15fill_round_rectERNS0_7ContextERKNS0_9RectStateENS_4Vec2IdEEjj
double ContinuousReach() {
    return std::bit_cast<double>(0x3FF875696E58A32Full);
}

//@re D QuartzCore __ZN2CA3OGL15fill_round_rectERNS0_7ContextERKNS0_9RectStateENS_4Vec2IdEEjj
float SupercircleParameter(double side, double reach) {
    // (side * -1.4457785175867517) / reach + 2.8915570351735034 (0xBFF721E8A7A4B61B, 0x400721E8A7A4B61B), clamped.
    const double v = side * std::bit_cast<double>(0xBFF721E8A7A4B61Bull) / reach + std::bit_cast<double>(0x400721E8A7A4B61Bull);
    const double c = v > 1.0 ? 1.0 : v;
    return static_cast<float>(c < 0.0 ? 0.0 : c);
}

//@re D QuartzCore __ZN2CA3OGL15fill_round_rectERNS0_7ContextERKNS0_9RectStateENS_4Vec2IdEEjj
void FillRoundRect(Frame& c, const F::RectState& state, double radiusX, double radiusY, unsigned mask, unsigned curve) {
    const F::Rect& r = *state.rect;
    if (!(std::min(r.w, r.h) > 0.0)) return;
    double sx, sy;
    ScaleOf(*state.transform, sx, sy);
    const double reach = ContinuousReach();
    const double x = curve != 0 ? radiusX * reach : radiusX, y = curve != 0 ? radiusY * reach : radiusY;
    const double pixels = std::max(sx * x, sy * y);
    if (mask == 0 || !(pixels >= 1.0)) return FillRect(c, state);
    F::DrawState& d = c.draw_state;
    d.fragment_shader = d.vertex_word == kColorOne ? 1 : 3;
    d.byte_12 = 0;
    float range[2];
    if (curve != 0) {
        float parameters[2];
        Parameters(r, x, y, parameters);
        c.BindSupercircle(0, static_cast<int>(std::ceil(pixels)), range, curve, parameters);
    } else {
        c.BindCircle(0, static_cast<int>(std::ceil(pixels)), range);
    }
    double xs[4] = {r.x, r.x + x, r.w + r.x - x, r.w + r.x};
    double ys[4] = {r.y, r.y + y, r.h + r.y - y, r.h + r.y};
    const float lo = range[0], hi = range[1], mid = lo + (hi - lo) * 0.5f;
    float s[4] = {lo, mid, mid, hi}, t[4] = {lo, mid, mid, hi};
    const bool square = std::fabs(r.w - r.h) < 0.000001 && std::fabs(r.w + x * -2.0) < 1.0 && std::fabs(x - y) < 0.000001;
    const bool fractional = (state.edge_mask & 0xF) != 0 && (state.bits & 9) != 0;
    if (square && mask == 15 && !fractional) {
        const float q[4] = {lo, lo, hi, hi};
        F::emit_one_part_rect(c, state, q, nullptr, 0);
        c.array.vertex_count = 0, c.array.index_count = 0, c.array.index_cursor = c.array.index_storage;
    } else {
        ClampNinePartRect(xs, ys, s, t, nullptr, nullptr);
        const double area = sy * sx * ((xs[2] - xs[1]) * (ys[2] - ys[1]));
        const std::uint32_t flags = ((area < FunctionChangeThreshold(c) ? 0u : 0x4000u) | (mask << 19)) ^ 0x780000u;
        EmitNinePartRect(c, state, xs, ys, s, t, nullptr, nullptr, flags);
    }
    d.vertex_shader = 0;   // unbind_image(null, 0)
    d.fragment_shader = 0;
}

namespace {

// clamp_twenty_part_rect and the 8 by 8 clamp: the pairs (i, n - 1 - i) that cross are met at their midpoint (narrowed),
// the coordinates of both interpolated as clamp_nine_part_rect does.
//@re D QuartzCore __ZN2CA3OGL21clamp_twenty_part_rectEPdS1_PfS2_S2_S2_
void ClampPairs(int n, double* p, float* a, float* b) {
    for (int i = 1; i <= n / 2 - 1; ++i) {
        const int j = n - 1 - i;
        if (!(p[i] > p[j])) continue;
        const double m = static_cast<float>((p[j] + p[i]) * 0.5);
        const auto f = static_cast<float>((m - p[0]) / (p[i] - p[0]));
        p[j] = p[i] = m;
        for (float* q : {a, b}) {
            q[i] = std::fma(q[i] - q[0], f, q[0]);
            q[j] = std::fma(q[j] - q[n - 1], f, q[n - 1]);
        }
    }
}

} // namespace

//@re D QuartzCore __ZN2CA3OGL17stroke_round_rectERNS0_7ContextERKNS0_9RectStateEddjj
void StrokeRoundRect(Frame& c, const F::RectState& state, double radius, double width, unsigned mask, unsigned curve) {
    double sx, sy;
    ScaleOf(*state.transform, sx, sy);
    const double reach = curve != 0 ? radius * ContinuousReach() : radius;
    const auto n = static_cast<std::int64_t>(std::ceil(std::max(sx, sy) * reach));
    const double edge = n >= 2 ? reach : width * 1.1;   // R
    if (!(width > 0.001)) return;
    const F::Rect& r = *state.rect;
    if (width + width >= r.w || width + width >= r.h) {
        if (n > 1) return FillRoundRect(c, state, radius, radius, 15, 0);
        return FillRect(c, state);
    }
    if (!(std::min(r.w, r.h) > 0.0)) return;
    F::DrawState& d = c.draw_state;
    const std::uint32_t flags = (mask << 19) ^ 0x780000u;
    float range[2];
    double inner;   // D
    if (n > 1) {
        if (curve != 0) {
            float parameters[2];
            Parameters(r, reach, reach, parameters);
            c.BindSupercircle(0, static_cast<int>(n), range, curve, parameters);
        } else {
            c.BindCircle(0, static_cast<int>(n), range);
        }
        inner = reach - width;
        if (inner <= 0.01) {
            // The inner edge has no curve: one coverage on unit 0 and the stroke's own two coordinate pairs.
            d.fragment_shader = d.vertex_word == kColorOne ? 1 : 3;
            d.byte_12 = 0;
            const float lo = range[0], hi = range[1], mid = std::fma(hi - lo, 0.5f, lo);
            const double x = r.x, y = r.y, x1 = r.w + r.x, y1 = r.h + r.y;
            if (inner >= -0.01) {
                const double xs[4] = {x, x + reach, x1 - reach, x1}, ys[4] = {y, y + reach, y1 - reach, y1};
                const float s[4] = {lo, mid, mid, hi}, u[4] = {lo, hi, lo, hi};
                EmitEightPartRect(c, state, xs, ys, s, s, u, u, flags);
            } else {
                const double xs[6] = {x, x + reach, x + width, x1 - width, x1 - reach, x1};
                const double ys[6] = {y, y + reach, y + width, y1 - width, y1 - reach, y1};
                const float s[6] = {lo, mid, mid, mid, mid, hi}, u[6] = {lo, mid, hi, lo, mid, hi};
                EmitTwentyFourPartRect(c, state, xs, ys, s, s, u, u, flags);
            }
            d.fragment_shader = 0;
            d.vertex_shader = 0;   // unbind_image(0)
            return;
        }
    } else {
        c.BindSquare(0, range);
        inner = width * 0.10000000000000009;
    }
    d.fragment_shader = 6;   // C * I0 * (1 - I1.a)
    const double x = r.x, y = r.y, x1 = r.w + r.x, y1 = r.h + r.y;
    if (curve == 0) {
        if (mask == 15 && n > 1) {
            c.BindCircle(1, static_cast<int>(n), range);
            const float lo1 = range[0], hi1 = range[1];
            const double xs0[6] = {x, x + width, x + radius, x1 - radius, x1 - width, x1};
            const double ys0[6] = {y, y + width, y + radius, y1 - radius, y1 - width, y1};
            double xs[6], ys[6];
            std::copy(xs0, xs0 + 6, xs), std::copy(ys0, ys0 + 6, ys);
            const float h = (hi1 - lo1) * 0.5f, mid = h + lo1;
            const auto s1 = static_cast<float>(std::fma(width / radius, static_cast<double>(h), static_cast<double>(lo1)));
            const auto s4 = static_cast<float>(std::fma(width / radius, static_cast<double>(mid - hi1), static_cast<double>(hi1)));
            float s[6] = {lo1, s1, mid, mid, s4, hi1}, t[6];
            std::copy(s, s + 6, t);
            const auto k = static_cast<float>(0.5 - radius * 0.5 / inner);
            float u[6] = {std::fma(hi1 - lo1, k, lo1), lo1, mid, mid, hi1, std::fma(lo1 - hi1, k, hi1)}, v[6];
            std::copy(u, u + 6, v);
            ClampPairs(6, xs, s, u);
            ClampPairs(6, ys, t, v);
            EmitTwentyPartRect(c, state, xs, ys, s, t, u, v, flags | 0x800);
        } else {
            if (n > 1) c.BindCircle(1, static_cast<int>(n), range);
            else c.BindSquare(1, range);
            const float lo1 = range[0], hi1 = range[1], mid = std::fma(hi1 - lo1, 0.5f, lo1);
            double xs[4] = {x, x + edge, x1 - edge, x1}, ys[4] = {y, y + edge, y1 - edge, y1};
            const auto k = static_cast<float>(0.5 - edge * 0.5 / inner);
            float s[4] = {lo1, mid, mid, hi1}, t[4] = {lo1, mid, mid, hi1};
            float u[4] = {std::fma(hi1 - lo1, k, lo1), mid, mid, std::fma(lo1 - hi1, k, hi1)}, v[4];
            std::copy(u, u + 4, v);
            ClampNinePartRect(xs, ys, s, t, u, v);
            EmitNinePartRect(c, state, xs, ys, s, t, u, v, flags | 0x800);
        }
    } else {
        const double ir = std::max(radius - width, 0.0) * ContinuousReach();   // the inner reach
        float parameters[2] = {SupercircleParameter(r.w - width - width, ir), SupercircleParameter(r.h - width - width, ir)};
        c.BindSupercircle(1, static_cast<int>(n), range, curve, parameters);
        const float lo1 = range[0], hi1 = range[1];
        double xs[8] = {x, x + width, x + width + ir, x + edge, x1 - edge, x1 - width - ir, x1 - width, x1};
        double ys[8] = {y, y + width, y + width + ir, y + edge, y1 - edge, y1 - width - ir, y1 - width, y1};
        const float h = (hi1 - lo1) * 0.5f, mid = h + lo1;
        const auto at = [&](double k, double from, double to) { return static_cast<float>(std::fma(k, to, from)); };
        const float s1 = at(width / edge, lo1, h), s2 = at((ir + width) / edge, lo1, h);
        const float s5 = at((ir + width) / edge, hi1, mid - hi1), s6 = at(width / edge, hi1, mid - hi1);
        float s[8] = {lo1, s1, s2, mid, mid, s5, s6, hi1}, t[8];
        std::copy(s, s + 8, t);
        const auto k = static_cast<float>(width * -0.5 / (ir == 0.0 ? inner : ir));
        float u[8] = {std::fma(hi1 - lo1, k, lo1), lo1, mid, mid, mid, mid, hi1, std::fma(lo1 - hi1, k, hi1)}, v[8];
        std::copy(u, u + 8, v);
        ClampPairs(8, xs, s, u);
        ClampPairs(8, ys, t, v);
        EmitStrokeRing(c, state, xs, ys, s, t, u, v, flags | 0x800);
    }
    d.byte_12 = 0;   // unbind_image(null, 1)
    d.fragment_shader = 0;
    d.vertex_shader = 0;   // unbind_image(null, 0)
}


//@re D QuartzCore __ZN2CA3OGL19clip_nine_part_rectEPdS1_PfS2_S2_S2_RKNS_4RectE
bool ClipNinePartRect(double xs[4], double ys[4], float* s, float* t, float* u, float* v, const F::Rect& rect) {
    const auto axis = [](double* p, float* a, float* b, double origin, double size) {
        const double lo = static_cast<double>(static_cast<float>(origin));
        const double hi = static_cast<double>(static_cast<float>(size + lo));
        if (p[0] > hi || p[3] < lo) return false;
        for (int i = 1; i <= 3; ++i) {
            if (!(p[i] > hi)) continue;
            const auto f = static_cast<float>((hi - p[i - 1]) / (p[i] - p[i - 1]));
            for (float* q : {a, b})
                if (q != nullptr) q[i] = std::fma(q[i] - q[i - 1], f, q[i - 1]);
            p[i] = hi;
            for (int j = i + 1; j <= 3; ++j) {
                p[j] = hi;
                for (float* q : {a, b})
                    if (q != nullptr) q[j] = q[i];
            }
            break;
        }
        for (int i = 2; i >= 0; --i) {
            if (!(p[i] < lo)) continue;
            const auto f = static_cast<float>((lo - p[i]) / (p[i + 1] - p[i]));
            for (float* q : {a, b})
                if (q != nullptr) q[i] = q[i] + (q[i + 1] - q[i]) * f;
            p[i] = lo;
            for (int j = i - 1; j >= 0; --j) {
                p[j] = lo;
                for (float* q : {a, b})
                    if (q != nullptr) q[j] = q[i];
            }
            break;
        }
        return true;
    };
    if (!axis(xs, s, u, rect.x, rect.w)) return false;
    return axis(ys, t, v, rect.y, rect.h);
}

//@re D QuartzCore __ZN2CA3OGL19fill_round_rect_texERNS0_7ContextERKNS0_9RectStateENS_4Vec2IdEEPKfjjPKNS_4RectE
void FillRoundRectTex(Frame& c, const F::RectState& state, double radiusX, double radiusY, const float q[4], unsigned mask,
                      unsigned curve, const F::Rect* rect) {
    const F::Rect& r = *state.rect;
    if (!(std::min(r.w, r.h) > 0.0)) return;
    double sx, sy;
    ScaleOf(*state.transform, sx, sy);
    const double reach = ContinuousReach();
    const double rx = curve != 0 ? radiusX * reach : radiusX, ry = curve != 0 ? radiusY * reach : radiusY;
    if (sx * rx < 1.0 || sy * ry < 1.0 || mask == 0) return FillRectTex(c, state, q);
    F::DrawState& d = c.draw_state;
    d.fragment_shader = 5;
    const int n = static_cast<int>(std::max(std::ceil(sx * rx), std::ceil(sy * ry)));
    float range[2];
    if (curve != 0) {
        float parameters[2];
        Parameters(r, rx, ry, parameters);
        c.BindSupercircle(1, n, range, curve, parameters);
    } else {
        c.BindCircle(1, n, range);
    }
    double xs[4] = {r.x, r.x + rx, r.w + r.x - rx, r.w + r.x};
    double ys[4] = {r.y, r.y + ry, r.h + r.y - ry, r.h + r.y};
    const auto fx = static_cast<float>(rx / r.w), fy = static_cast<float>(ry / r.h);
    float s[4] = {q[0], std::fma(q[2] - q[0], fx, q[0]), std::fma(q[0] - q[2], fx, q[2]), q[2]};
    float t[4] = {q[1], std::fma(q[3] - q[1], fy, q[1]), std::fma(q[1] - q[3], fy, q[3]), q[3]};
    const float lo = range[0], hi = range[1], mid = std::fma(hi - lo, 0.5f, lo);
    float u[4] = {lo, mid, mid, hi}, v[4] = {lo, mid, mid, hi};
    const bool fractional = (state.edge_mask & 0xF) != 0 && (state.bits & 9) != 0;
    const bool square = std::fabs(r.w - r.h) < 0.000001 && std::fabs(r.w - 2.0 * rx) < 1.0 && std::fabs(rx - ry) < 0.000001;
    if (square && !fractional && mask == 15 && rect == nullptr) {
        const float coverage[4] = {lo, lo, hi, hi};
        F::emit_one_part_rect(c, state, q, coverage, 0);
        c.array.vertex_count = 0, c.array.index_count = 0, c.array.index_cursor = c.array.index_storage;
    } else {
        ClampNinePartRect(xs, ys, s, t, u, v);
        const double area = sx * sy * (xs[2] - xs[1]) * (ys[2] - ys[1]);
        std::uint32_t flags = area >= FunctionChangeThreshold(c) ? 0x2000u : 0u;
        flags = ((flags & 0xFF87FFFFu) | (mask << 19)) ^ 0xF80000u;
        if (rect == nullptr || ClipNinePartRect(xs, ys, s, t, u, v, *rect)) EmitNinePartRect(c, state, xs, ys, s, t, u, v, flags);
    }
    d.byte_12 = 0;   // unbind_image(null, 1)
    d.fragment_shader = 0;
}

//@re D QuartzCore __ZN2CA3OGL23render_solid_backgroundERNS0_8RendererEPKNS0_5LayerENS0_13ExtendedColorEPNS_6Render7PatternEf
void RenderSolidBackground(Frame& c, const LayerPaint& layer) {
    if (!layer.hasBackground) return;
    const std::uint64_t colour = Times(layer.gstateColor, WordOf(layer.backgroundColor));
    if (colour == 0 && !F::need_transparent_source(c)) return;
    F::Rect moved = layer.bounds;
    moved.apply_transform(*layer.transform);
    if (!F::shape_intersects(c.gstate->clip, IntegerBounds(moved))) return;
    const std::uint32_t bits = RectFilterBits(layer.bounds, *layer.transform, TransformFilterBits(*layer.transform, 1, 1), 1, 1);
    F::DrawState& d = c.draw_state;
    // dword_18E1189A0: the opaque bit for blends 0, 1 and 3.
    constexpr std::uint32_t kOpaqueBit[4] = {0x1000, 0x1000, 0, 0x1000};
    const bool alphaOne = static_cast<std::uint16_t>(colour >> 48) == kHalfOne;
    const std::uint32_t opaque = alphaOne && d.blend <= 3 ? kOpaqueBit[d.blend] : 0;
    double radius = RadiusOf(layer.cornerRadius, layer.bounds);
    if (layer.cornersCutByMaskCorners) radius = 0.0;
    const bool fractional = (bits & 9) != 0 && (layer.edgeMask & 0xF) != 0;
    const bool solid = alphaOne && !fractional && radius == 0.0;
    if (d.blend >= 2 && (d.blend != 3 || !solid)) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
    d.vertex_word = colour;
    F::RectState state;
    state.rect = &layer.bounds;
    state.transform = layer.transform;
    state.bits = opaque | bits;
    state.edge_mask = layer.edgeMask;
    FillRoundRect(c, state, radius, radius, layer.maskedCorners, layer.cornerCurve);
    d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
}

namespace {

// The four halves times the opacity byte over 255, then the gstate's colour unless it is 1.
//@re D QuartzCore __ZN2CA3OGL16set_shadow_colorERNS0_7ContextENS0_13ExtendedColorEi
std::uint64_t ShadowColour(std::uint64_t gstate, std::uint64_t colour, std::uint8_t opacity) {
    const float alpha = static_cast<float>(opacity) * 0.003921569f;
    const float scale[4] = {alpha, alpha, alpha, alpha};
    float c[4];
    for (int i = 0; i < 4; ++i) c[i] = FloatOf(static_cast<std::uint16_t>(colour >> (16 * i))) * scale[i];
    return gstate == kColorOne ? WordOf(c) : Times(gstate, WordOf(c));
}

// The nine parts about the shape, the middle in the plain colour (flag 0x4000); texcoord0 from the corners' inner points in units of their
// reach, the least float in the middle.
//@re D QuartzCore __ZN2CA3OGL22emit_shadow_round_rectERNS0_7ContextERNS_4RectERKNS_4Vec2IfEEddNS0_13ExtendedColorEibbjjRKNS_9TransformEf
void EmitShadowProfile(Frame& c, const LayerPaint& layer, const F::Rect& rect) {
    F::DrawState& d = c.draw_state;
    const ShadowProfile& shadow = *layer.shadowProfile;
    d.vertex_word = ShadowColour(layer.gstateColor, WordOf(layer.shadowColor), layer.shadowOpacity);
    d.fragment_shader = 3;
    c.BindRoundedGaussian(shadow.uniform);
    d.byte_12 = 0;
    F::RectState state;
    state.rect = &rect;
    state.transform = layer.transform;
    state.bits = 63;
    state.edge_mask = 0;
    const double xs[4] = {rect.x - shadow.outer, rect.x + shadow.reach, rect.x + rect.w - shadow.reach, rect.x + rect.w + shadow.outer};
    const double ys[4] = {rect.y - shadow.outer, rect.y + shadow.reach, rect.y + rect.h - shadow.reach, rect.y + rect.h + shadow.outer};
    const auto edge = static_cast<float>((shadow.outer + shadow.reach) / shadow.reach);
    const float at[4] = {edge, std::numeric_limits<float>::min(), std::numeric_limits<float>::min(), edge};
    EmitNinePartRect(c, state, xs, ys, at, at, nullptr, nullptr, 0x4000);
    d.fragment_shader = 0;
    d.vertex_shader = 0;
}

} // namespace

//@re D QuartzCore __ZN2CA3OGL18render_shadow_pathERNS0_8RendererEPKNS0_5LayerE
void RenderShadowPath(Frame& c, const LayerPaint& layer) {
    if (layer.shadow == nullptr && layer.shadowProfile == nullptr) return;
    F::DrawState& d = c.draw_state;
    if (d.blend >= 2) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
    F::Rect rect = layer.shadowRect;
    rect.x += layer.shadowOffset[0], rect.y += layer.shadowOffset[1];
    if (layer.shadowProfile != nullptr) {
        EmitShadowProfile(c, layer, rect);
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
        return;
    }
    c.BindTexture(layer.shadow, 0, 1, 1, 0.0f);
    d.vertex_shader = 25;   // image_parameters for format 9: the alpha in all four channels
    d.vertex_word = ShadowColour(layer.gstateColor, WordOf(layer.shadowColor), layer.shadowOpacity);
    d.fragment_shader = d.vertex_word == kColorOne ? 1 : 3;
    d.byte_12 = 0;
    F::RectState state;
    state.rect = &rect;
    state.transform = layer.transform;
    state.bits = 63;
    state.edge_mask = 0;
    const float q[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    F::emit_one_part_rect(c, state, q, nullptr, 0);
    c.array.vertex_count = 0, c.array.index_count = 0, c.array.index_cursor = c.array.index_storage;
    d.fragment_shader = 0;
    d.vertex_shader = 0;   // unbind_image(0)
    c.BindTexture(nullptr, 0, 1, 1, 0.0f);
    d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
}

//@re D QuartzCore __ZN2CA3OGL13render_borderERNS0_8RendererEPKNS0_5LayerE
void RenderBorder(Frame& c, const LayerPaint& layer) {
    if (!(layer.borderWidth > 0.001f)) return;
    const std::uint64_t colour = Times(layer.gstateColor, WordOf(layer.borderColor));
    if (colour == 0 && !F::need_transparent_source(c)) return;
    if (layer.borderPattern) throw std::logic_error("NOT VERIFIED: a border pattern (fill_pattern_rect and the ImageRenderBorder surface), R12 R13");
    F::Rect rect = layer.bounds;
    double radius = RadiusOf(layer.cornerRadius, layer.bounds);
    double width = layer.borderWidth;
    const auto widest = std::max(rect.w, rect.h), narrowest = std::min(rect.w, rect.h);
    if (layer.borderOutset) {
        if (widest < std::numeric_limits<double>::max() && narrowest > 0.0) {
            rect.x -= 1.0, rect.y -= 1.0;
            rect.w = 1.0 + 1.0 + rect.w, rect.h = 1.0 + 1.0 + rect.h;
            if (rect.w <= 0.0 || rect.h <= 0.0) rect = F::Rect {0, 0, 0, 0};
        }
        radius += 1.0, width += 1.0;
    }
    if (layer.borderOffset != 0.0f) {
        const double off = layer.borderOffset;
        radius = radius + off >= 0.0 ? radius + off : 0.0;
        if (std::max(rect.w, rect.h) < std::numeric_limits<double>::max() && std::min(rect.w, rect.h) > 0.0) {
            rect.x -= off, rect.y -= off;
            rect.w += off + off, rect.h += off + off;
            if (rect.w <= 0.0 || rect.h <= 0.0) rect = F::Rect {0, 0, 0, 0};
        }
    }
    F::Rect moved = rect;
    moved.apply_transform(*layer.transform);
    if (!F::shape_intersects(c.gstate->clip, IntegerBounds(moved))) return;
    const std::uint32_t bits = RectFilterBits(rect, *layer.transform, TransformFilterBits(*layer.transform, 1, 1), 1, 1);
    F::DrawState& d = c.draw_state;
    if (d.blend >= 2) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
    d.vertex_word = colour;
    F::RectState state;
    state.rect = &rect;
    state.transform = layer.transform;
    state.bits = bits;
    state.edge_mask = layer.edgeMask;
    StrokeRoundRect(c, state, radius, width, layer.maskedCorners, layer.cornerCurve);
    d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
}

//@re D QuartzCore __ZN2CA3OGL16ContentsGeometryC2ERKNS0_5LayerERKNS0_6GstateEPNS_6Render7TextureEPNS8_6ObjectEPNS0_7ContextE
ContentsGeometry GeometryOf(const LayerPaint& layer, const ContentsPaint& contents) {
    ContentsGeometry out;
    // The source in contents points: the texels over contentsScale (a reciprocal, then a product), narrowed by
    // contentsRect.
    double w = contents.width, h = contents.height;
    if (contents.contentsScale != 1.0) {
        const double k = 1.0 / contents.contentsScale;
        w *= k, h *= k;
    }
    std::uint32_t flags = contents.contentsOpaque ? 0x80u : 0u;
    float q[4] = {0, 0, 1, 1};
    bool coordinatesSet = false;
    if (contents.hasContentsRect) {
        const double* cr = contents.contentsRect;
        for (int i = 0; i < 4; ++i) q[i] = static_cast<float>(cr[i]);
        coordinatesSet = true;
        flags |= 0x100;
        w *= cr[2] - cr[0];
        h *= cr[3] - cr[1];
    }
    // The gravity: skipped for resize at the origin with the bounds the source's size.
    const F::Rect& b = layer.bounds;
    double C[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    double scale[2] = {1.0, 1.0};
    if (!(contents.gravity == 9 && b.x == 0.0 && b.y == 0.0 && b.w == w && b.h == h)) {
        double t[2];
        Gravity(contents.gravity, b, w, h, t, scale);
        // append_contents_transform: translate, then scale unless the identity; s.x takes s.y's value when their bit
        // patterns are within 3 of each other.
        C[12] = t[0], C[13] = t[1];
        if (!(scale[0] == 1.0 && scale[1] == 1.0)) {
            const auto bx = std::bit_cast<std::int64_t>(scale[0]), by = std::bit_cast<std::int64_t>(scale[1]);
            if (static_cast<std::uint64_t>(bx - by + 3) <= 6) scale[0] = scale[1];
            C[0] = scale[0], C[5] = scale[1];
        }
    }
    F::Transform placed = ConcatLeft(*layer.transform, C);
    F::Rect source {0, 0, w, h};
    F::Rect destination = source;
    destination.apply_transform(placed);
    const bool rectilinear = (placed.flags & F::Transform::kMatrix) == 0 ||
                             ((placed.m[1] == 0.0 && placed.m[4] == 0.0) || (placed.m[0] == 0.0 && placed.m[5] == 0.0));
    if (contents.alignsToPixels && rectilinear) {
        const bool whole = std::trunc(destination.x) == destination.x && std::trunc(destination.y) == destination.y &&
                           std::trunc(destination.w) == destination.w && std::trunc(destination.h) == destination.h;
        if (!whole && std::min(destination.w, destination.h) > 0.0) {
            const double nx = std::round(destination.x), ny = std::round(destination.y);
            placed.m[12] += nx - destination.x, placed.m[13] += ny - destination.y;
            destination.x = nx, destination.y = ny;
        }
    }
    const double p = contents.contentsScale;
    flags |= RectFilterBits(source, placed, TransformFilterBits(placed, p, p), p, p);
    if (contents.flipBit) flags ^= 0x200;
    // contentsCenter (ContentsGeometry's constructor, 0x18de312c8..0x18de3134c): with a scale other than (1, 1). Unless
    // literalContentsCenter an axis without extent is widened by half a texel each way; the edges in points are the source's
    // size over the scale times the centre.
    out.hasCenter = false;
    if (contents.hasContentsCenter && !(scale[0] == 1.0 && scale[1] == 1.0)) {
        if (contents.flipBit) throw std::logic_error("NOT VERIFIED: contentsCenter over a flipped image (unrotate_texcoords), ContentsGeometry26B131.md");
        double c0 = contents.contentsCenter[0], c1 = contents.contentsCenter[1], c2 = contents.contentsCenter[2], c3 = contents.contentsCenter[3];
        if (!contents.literalContentsCenter) {
            if (!(c2 > c0)) c0 -= 0.5 / contents.width, c2 += 0.5 / contents.width;
            if (!(c3 > c1)) c1 -= 0.5 / contents.height, c3 += 0.5 / contents.height;
        }
        const double qx = w / scale[0], qy = h / scale[1];
        out.hasCenter = true;
        out.center[0] = static_cast<float>(c0), out.center[1] = static_cast<float>(c1);
        out.center[2] = static_cast<float>(c2), out.center[3] = static_cast<float>(c3);
        out.centerLow[0] = qx * c0, out.centerLow[1] = qy * c1;
        out.centerHigh[0] = std::fma(c2 - 1.0, qx, w), out.centerHigh[1] = std::fma(c3 - 1.0, qy, h);
    }
    // The rounded-image form.
    double radius = RadiusOf(layer.cornerRadius, b);
    const bool cDiagonal = C[0] > 0.0 && C[5] > 0.0;
    bool rounded = !out.hasCenter && radius != 0.0 && contents.roundedImageFlags && contents.masksToBounds && (cDiagonal || layer.maskedCorners == 15);
    F::Rect keptSource = source;
    float unit[4] {};
    double radiusX = radius, radiusY = radius;
    if (rounded) {
        // The bounds through C's inverse (Transform::invert, mat4_apply_to_rect at 0x18de31858..0x18de31868).
        const double ix = 1.0 / C[0], iy = 1.0 / C[5];
        F::Rect back {(b.x - C[12]) * ix, (b.y - C[13]) * iy, b.w * ix, b.h * iy};
        if ((layer.edgeMask & 0xF) != 0) {
            const double inset = std::bit_cast<double>(0x3F50624DD2F1A9FCull);
            const F::Rect in {back.x + inset, back.y + inset, back.w - 2 * inset, back.h - 2 * inset};
            rounded = in.x >= source.x && in.y >= source.y && in.x + in.w <= source.x + source.w && in.y + in.h <= source.y + source.h;
        }
        if (rounded) {
            radiusX = radius * ix, radiusY = radius * iy;
            unit[0] = static_cast<float>((back.x - source.x) / source.w);
            unit[1] = static_cast<float>((back.y - source.y) / source.h);
            unit[2] = static_cast<float>((back.x + back.w - source.x) / source.w);
            unit[3] = static_cast<float>((back.y + back.h - source.y) / source.h);
            source = back;
        }
    }
    out.source = source, out.keptSource = keptSource, out.destination = IntegerBounds(destination);
    out.placed = placed;
    out.flags = flags;
    out.coordinatesSet = coordinatesSet, out.rounded = rounded;
    std::memcpy(out.coordinates, q, sizeof q);
    std::memcpy(out.unit, unit, sizeof unit);
    out.radius[0] = radiusX, out.radius[1] = radiusY;
    return out;
}

namespace {

// prepare_9_slice: one axis of the source (`lo`, `hi`) cut at the points `line1`, `line2` (the centre's edges in points);
// `range` the texcoord range (min at [0], max at [2]) and `centre` the centre's fractions of it ([0], [2]) as the two
// coordinates of the part; xs gets the part's lines, s their coordinates. Three parts, or one when the centre is not inside.
//@re D QuartzCore __ZN2CA3OGL12_GLOBAL__N_115prepare_9_sliceEddddPKfS3_PdPf
int Prepare9Slice(double lo, double hi, double line1, double line2, const float* range, const float* centre, double xs[4], float s[4]) {
    xs[0] = lo;
    if (line1 > lo || line2 < hi) {
        if (hi < line1) line1 = hi;
        if (lo > line1) line1 = lo;
        if (hi < line2) line2 = hi;
        if (lo <= line2) lo = line2;
        xs[1] = line1, xs[2] = lo, xs[3] = hi;
        const float first = range[0];
        s[0] = first;
        s[1] = first + (range[2] - first) * centre[0];
        s[2] = range[0] + (range[2] - range[0]) * centre[2];
        s[3] = range[2];
        if (line1 > lo) {
            const double middle = (lo + line1) * 0.5;
            xs[1] = middle, xs[2] = middle;
        }
        return 3;
    }
    xs[1] = hi;
    s[0] = range[0], s[1] = range[2];
    return 1;
}

} // namespace

// ContentsGeometry::fill_and_unbind's contentsCenter branch: texture function 1 for opaque white else 3, the source cut into
// the nine parts (or fewer) and drawn by emit_n_part_rect; nothing when a side of the source is empty.
//@re D QuartzCore __ZN2CA3OGL16ContentsGeometry14fill_and_unbindERNS0_7ContextEPNS0_7TextureEPKNS0_14RectStateE
static void FillContentsCenter(Frame& c, const F::RectState& state, const ContentsGeometry& g, const float q[4]) {
    const F::Rect& source = g.source;
    if (!(std::min(source.w, source.h) > 0.0)) return;
    if ((state.edge_mask & 0xF) != 0 && (state.bits & 9) != 0)
        throw std::logic_error("NOT VERIFIED: contentsCenter under an antialiased edge (prepare_9_slice_aa, texture function 5), ContentsGeometry26B131.md");
    F::DrawState& d = c.draw_state;
    double xs[4], ys[4];
    const double area = RectNinePartSourceXy(source, *state.transform, xs, ys);
    d.fragment_shader = d.vertex_word == kColorOne ? 1 : 3;
    d.byte_12 = 0;
    float s[4], t[4];
    const int nx = Prepare9Slice(source.x, source.w + source.x, g.centerLow[0], g.centerHigh[0], q, g.center, xs, s);
    const int ny = Prepare9Slice(source.y, source.h + source.y, g.centerLow[1], g.centerHigh[1], q + 1, g.center + 1, ys, t);
    EmitNPartRect(c, state, nx, ny, xs, ys, s, t, nullptr, nullptr, area >= FunctionChangeThreshold(c) ? 0x2000u : 0u);
    d.fragment_shader = 0;
}

//@re D QuartzCore __ZN2CA3OGL26render_contents_backgroundERNS0_8RendererEPKNS0_5LayerE
void RenderContents(Frame& c, const LayerPaint& layer, const ContentsPaint& contents) {
    if (contents.texture == nullptr) return;
    ContentsGeometry g = GeometryOf(layer, contents);
    if (!F::shape_intersects(c.gstate->clip, g.destination)) return;
    const std::uint32_t flags = g.flags;
    float* q = g.coordinates;
    const float* unit = g.unit;
    // bind_image: both filters nearest when flags & 0x13F is 0; the image function 0 of an 8-bit image, 1 when it is
    // opaque (contentsOpaque) on a destination with alpha.
    const bool nearest = (flags & 0x13F) == 0;
    const unsigned minification = contents.minificationFilter == kTextureFilterLanczos ? 1u : contents.minificationFilter;
    c.BindTexture(contents.texture, 0, nearest ? 0 : minification, nearest ? 0 : contents.magnificationFilter, contents.lodBias);
    // fill_and_unbind with a filter: the image made smaller first, and that drawn linear.
    DownsampledImage smaller;
    if (contents.minificationFilter == kTextureFilterLanczos && !g.hasCenter) {
        const double* const m = g.placed.m;
        const double scaleX = std::hypot(m[0], m[1]) / contents.contentsScale, scaleY = std::hypot(m[4], m[5]) / contents.contentsScale;
        if (DownsamplesAt(scaleX, scaleY) && c.GetContext().SurfaceOf(contents.texture) != nullptr) {
            smaller = DownsampleImage(c, contents.texture, scaleX, scaleY);
            c.bind_surface(smaller.surface, 0, 1, 1, 0.0f);
        }
    }
    if ((flags & 0x80) != 0) c.draw_state.vertex_shader = 1;
    // bind_image_impl's out pair, flipped in t when the geometry's 0x200 clear differs from the image's flag 0x800.
    float out[4] = {0, 0, 1, 1};
    if (((flags & 0x200) == 0) != contents.imageFlag800) out[1] = 1, out[3] = 0;
    if (!g.coordinatesSet) std::memcpy(q, out, sizeof out);
    else
        for (int i = 0; i < 4; i += 2) {
            q[i] = std::fma(q[i], out[2] - out[0], out[0]);
            q[i + 1] = std::fma(q[i + 1], out[3] - out[1], out[1]);
        }
    if (smaller.surface != nullptr) q[0] *= smaller.width, q[2] *= smaller.width, q[1] *= smaller.height, q[3] *= smaller.height;
    // The colour: contentsMultiplyColor times the gstate's.
    F::DrawState& d = c.draw_state;
    d.vertex_word = Times(layer.gstateColor, WordOf(contents.multiplyColor));
    // render_contents_background: the draw blends unless the blend is below 2, or is 3 over an opaque image of opaque
    // colour (0x18dd8b638, the test of state+496 after the colour).
    const bool opaqueImage = static_cast<std::uint16_t>(d.vertex_word >> 48) == kHalfOne && (flags & 0x80) != 0;
    if (d.blend >= 2 && !(d.blend == 3 && opaqueImage)) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
    F::RectState state;
    state.rect = &g.source;
    state.transform = &g.placed;
    state.bits = flags;
    state.edge_mask = layer.edgeMask;
    if (contents.repeat) throw std::logic_error("NOT VERIFIED: contentsScaling repeat (tile_rect_tex_, tile_rect_tex9_), ContentsGeometry26B131.md Open");
    if (g.hasCenter) {
        FillContentsCenter(c, state, g, q);
    } else if (g.rounded) {
        const float mapped[4] = {std::fma(unit[0], q[2] - q[0], q[0]), std::fma(unit[1], q[3] - q[1], q[1]),
                                 std::fma(unit[2], q[2] - q[0], q[0]), std::fma(unit[3], q[3] - q[1], q[1])};
        FillRoundRectTex(c, state, g.radius[0], g.radius[1], mapped, layer.maskedCorners, layer.cornerCurve, &g.keptSource);
    } else {
        FillRectTex(c, state, q);
    }
    if (smaller.surface != nullptr) c.unbind_surface(smaller.surface, 0);
    d.vertex_shader = 0;   // unbind_image(image, 0)
    d.fragment_shader = 0;
    d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
}

// The element branch of LayerNode::apply at record +16 == 1 (SdfPathElement26B131.md 4.2): the contents through texture_cast, a
// ContentsGeometry over the layer, bind_image with the layer's filters, image function 46 (47, the distance in alpha, for the image
// formats 9, 23 and 24: not drawn), the uniform (one - zero, zero, n, g) with n 1 and g 0 for a float format, else
// (2^b - 1) / (2^(b-1) - 1) and -1 for b bits, then fill_and_unbind. The quad is drawn in one part (an antialiased edge's texture
// function 5 over this image function is not read, seam SdfContentsEdges).
//@re D QuartzCore __ZN2CA3OGL9LayerNode5applyEfPPNS0_7SurfaceEPf
void RenderSdfContents(Frame& c, const LayerPaint& layer, const ContentsPaint& contents, float zeroValueDistance, float oneValueDistance) {
    const Surface* const image = contents.texture != nullptr ? c.GetContext().ImageOf(contents.texture) : nullptr;
    if (image == nullptr) return;
    ContentsGeometry g = GeometryOf(layer, contents);
    if (!F::shape_intersects(c.gstate->clip, g.destination)) return;
    float* q = g.coordinates;
    c.BindTexture(contents.texture, 0, contents.minificationFilter, contents.magnificationFilter, contents.lodBias);
    float out[4] = {0, 0, 1, 1};
    if (((g.flags & 0x200) == 0) != contents.imageFlag800) out[1] = 1, out[3] = 0;
    if (!g.coordinatesSet) std::memcpy(q, out, sizeof out);
    else
        for (int i = 0; i < 4; i += 2) {
            q[i] = std::fma(q[i], out[2] - out[0], out[0]);
            q[i + 1] = std::fma(q[i + 1], out[3] - out[1], out[1]);
        }
    F::DrawState& d = c.draw_state;
    float n = 1.0f, bias = 0.0f;
    const PixelFormat format = image->format;
    if (format == PixelFormat::Bgra8Unorm) n = 255.0f / 127.0f, bias = -1.0f;
    else if (format != PixelFormat::Rgba16Float) throw std::logic_error("NOT VERIFIED: an SDF element's contents of this image format");
    d.sdf_uniforms = {};
    d.sdf_uniforms.arg = {oneValueDistance - zeroValueDistance, zeroValueDistance, n, bias};
    d.vertex_shader = 46;
    d.fragment_shader = 1;
    F::RectState state;
    state.rect = &g.source;
    state.transform = &g.placed;
    state.bits = g.flags;
    state.edge_mask = layer.edgeMask;
    F::emit_one_part_rect(c, state, q, nullptr, 0);
    c.array.vertex_count = 0;
    c.array.index_cursor = c.array.index_storage;
    c.array.index_count = 0;
    c.array.index_capacity = F::ArrayState::kIndexCapacityAfterFlush;
    d.vertex_shader = 0;   // unbind_image(image, 0)
    d.fragment_shader = 0;
}

// The contents' rectangle in the layer's space: the source's size (texels over contentsScale, narrowed by contentsRect)
// placed by the gravity, as render_contents_background places it.
//@own: the rectangle prepare_layer_contents unites, from the source size and compute_gravity_transform read above
F::Rect ContentsPlacement(const F::Rect& bounds, int width, int height, double contentsScale, const double contentsRect[4],
                          unsigned gravity) {
    double w = width, h = height;
    if (contentsScale != 1.0 && contentsScale != 0.0) {
        const double k = 1.0 / contentsScale;
        w *= k, h *= k;
    }
    w *= contentsRect[2] - contentsRect[0];
    h *= contentsRect[3] - contentsRect[1];
    if (gravity == 9 && bounds.x == 0.0 && bounds.y == 0.0 && bounds.w == w && bounds.h == h) return {0.0, 0.0, w, h};
    double t[2], k[2];
    Gravity(gravity, bounds, w, h, t, k);
    return {t[0], t[1], w * k[0], h * k[1]};
}

} // namespace Glassier::Render
