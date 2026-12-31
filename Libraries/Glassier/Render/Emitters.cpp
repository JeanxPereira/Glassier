#include "Render/Emitters.h"

#include <Glassier/Render/Frame.h>

#include "Material/Filter/ClippedArray.h"
#include "Material/Filter/SdfBounds.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <vector>

// Read from 26B131 (Glassier-Evidence Notes/QuartzCore/NinePartRect26B131.md, RenderLayerGraph26B131.md §Fractional
// positions; transform_filter_bits 0x18dd8d0bc and rect_filter_bits 0x18dd8d2ac read with this port from their listings).

namespace Glassier::Render {

namespace {

using F::Vertex;

// The draw colour of 1: four halves of 1.0 (0x3C00).
constexpr std::uint64_t kColorOne = 0x3C003C003C003C00ull;

// copysign(0.5, x) + x truncated (BSL with the sign mask, FADD, FRINTZ): x rounded half away from zero.
//@re D QuartzCore __ZN2CA3OGL21transform_filter_bitsERKNS_9TransformERKNS_4Vec2IdEE
double RoundHalfAway(double x) {
    return std::trunc(std::copysign(0.5, x) + x);
}

// The scale bits of a squared or plain axis scale `k` against the reference `p` (2 below, 4 above, by 0.001).
//@re D QuartzCore __ZN2CA3OGL21transform_filter_bitsERKNS_9TransformERKNS_4Vec2IdEE
std::uint32_t ScaleBits(double k, double p, std::uint32_t below, std::uint32_t above) {
    if (k < p - 0.001) return below;
    if (k > p + 0.001) return above;
    return 0;
}

// mat4_is_rectilinear: each of the two axes maps onto one target axis (m01 = m10 = 0, or m00 = m11 = 0), no
// perspective terms.
//@re D QuartzCore __ZN2CA8Mat4Impl19mat4_is_rectilinearEPKd
bool IsRectilinear(const F::Transform& t) {
    const double* m = t.m;
    if (m[3] != 0.0 || m[7] != 0.0) return false;
    return (m[1] == 0.0 && m[4] == 0.0) || (m[0] == 0.0 && m[5] == 0.0);
}

// The half of a float, rounded to nearest even (FCVT H, S).
//@own: IEEE binary16 from a float, the vertex colour's encoding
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

//@own: a float from IEEE binary16
float FloatOf(std::uint16_t h) {
    const std::uint32_t exponent = (h >> 10) & 0x1Fu, mantissa = h & 0x3FFu;
    float value = exponent == 0    ? std::ldexp(static_cast<float>(mantissa), -24)
                  : exponent == 31 ? INFINITY
                                   : std::ldexp(static_cast<float>(mantissa | 0x400u), static_cast<int>(exponent) - 25);
    return (h & 0x8000u) != 0 ? -value : value;
}

// The draw colour (state+8, four halves) times a fraction, half by half.
//@re D QuartzCore __ZN2CA3OGL9fill_rectERNS0_7ContextERKNS0_9RectStateE
std::uint64_t ScaledColor(std::uint64_t word, float k) {
    std::uint64_t out = 0;
    for (int i = 0; i < 4; ++i) {
        const auto h = static_cast<std::uint16_t>(word >> (16 * i));
        out |= std::uint64_t {HalfOf(FloatOf(h) * k)} << (16 * i);
    }
    return out;
}

//@own: the colour word into a vertex's +0x20 (array_rect's colour, unread, as emit_quad writes it)
void PutColor(Vertex& v, std::uint64_t word) {
    std::memcpy(v.tail, &word, sizeof word);
}

// The vertices a grid writes start at the array's storage; what the array holds is drawn first.
//@own: the frame's array flushed before a primitive writes from its start (CA's state changes flush it, unread)
void FlushPending(F::GlassDrawContext& c) {
    if (c.array.vertex_count != 0 || c.array.index_count != 0) c.array_flush();
    c.array.vertex_count = 0;
    c.array.index_cursor = c.array.index_storage;
    c.array.index_count = 0;
    c.array.index_capacity = F::ArrayState::kIndexCapacityAfterFlush;
}

// The clipped walk flushes the array as it ends, and a flush keeps what it drew (the walk draws the same quads again
// under each clip rectangle's scissor): what a primitive drew is let go so no later flush draws it again.
//@own: the array rewound after a walk, as emit_quad_indices rewinds it after its own flush
void Rewind(F::GlassDrawContext& c) {
    c.array.vertex_count = 0;
    c.array.index_cursor = c.array.index_storage;
    c.array.index_count = 0;
    c.array.index_capacity = F::ArrayState::kIndexCapacityAfterFlush;
}

//@re D QuartzCore __ZN2CA3OGL18aa_adjust_verticesEPNS0_6VertexEPKS1_mm
void AaAdjust(Vertex& a, const Vertex& b) {
    const float d[4] = {a.x - b.x, a.y - b.y, a.z - b.z, a.w - b.w};
    const float l = (d[0] * d[0] + d[1] * d[1]) + (d[2] * d[2] + d[3] * d[3]);
    if (l == 0.0f) return;
    const float k = (l == 1.0f ? 1.0f : 1.0f / std::sqrt(l)) * std::max(a.w, b.w);
    float* p = &a.x;
    for (int i = 0; i < 4; ++i) p[i] = std::fma(d[i], k, p[i]);
    float* ta = &a.s0;
    const float* tb = &b.s0;
    float e[4];
    for (int i = 0; i < 4; ++i) e[i] = ta[i] - tb[i];
    for (int i = 0; i < 4; ++i) ta[i] = std::fma(e[i], k, ta[i]);
}

// A skipped corner's copy takes its edge neighbour's texcoords from float `first` to the texcoord float count.
//@re D QuartzCore __ZN2CA3OGL37adjust_skipped_corner_vertices_simpleEPdPNS0_6VertexEjPfj
void TakeTexcoords(Vertex* v, int to, int from, int first, int count) {
    float* a = &v[to].s0;
    const float* b = &v[from].s0;
    for (int i = first; i < count; ++i) a[i] = b[i];
}

// The point (x, y, 0, 1) of each vertex into its position: the transform's matrix, or its translation in double.
//@re D QuartzCore __ZN2CA3OGL19emit_nine_part_rectERNS0_7ContextERKNS0_9RectStateEPKdS7_PKfS9_S9_S9_jf
void Place(Vertex* v, double (*points)[4], int count, const F::Transform& m) {
    if ((m.flags & 0x1F) != 0) {
        F::apply_to_point4(m, v, &points[0][0], static_cast<std::size_t>(count));
        return;
    }
    for (int i = 0; i < count; ++i) {
        v[i].x = static_cast<float>(points[i][0] + m.m[12]);
        v[i].y = static_cast<float>(points[i][1] + m.m[13]);
        v[i].z = static_cast<float>(points[i][2]);
        v[i].w = static_cast<float>(points[i][3]);
    }
}

// emit_nine_part_rect::indices and ::corner_skipped_indices (0x18e10e220, 0x18e10e268).
constexpr std::uint16_t kNineIndices[36] = {0, 1, 5, 4, 3, 7,  6,  2, 10, 11, 15, 14, 9, 13, 12, 8, 1, 2,
                                            6, 5, 4, 5, 9, 8,  6,  7, 11, 10, 9,  10, 14, 13, 5, 6, 10, 9};
constexpr std::uint16_t kNineSkippedIndices[52] = {0, 5, 4,  4,  16, 1,  5,  16, 3, 6,  2,  3, 17, 7, 6,  17, 15, 10,
                                                   11, 15, 18, 14, 10, 18, 12, 9, 13, 12, 19, 8, 9, 19, 1, 2, 6, 5,
                                                   4, 5,  9,  8,  6,  7,  11, 10, 9, 10, 14, 13, 5, 6, 10, 9};
// 0x18e118970: the order bit of corner quads 0..3.
constexpr std::uint32_t kCornerOrderBit[4] = {0x80000, 0x100000, 0x400000, 0x200000};

//@re D QuartzCore __ZN2CA3OGL21emit_mesh_with_centerERNS0_7ContextERKNS0_9RectStateEPKtmmmj
void EmitMeshWithCenter(F::GlassDrawContext& c, const F::RectState& state, const std::uint16_t* indices, std::uint64_t count,
                        std::uint64_t centre, std::uint64_t vertices, std::uint32_t flags) {
    if ((flags & 0x800) != 0) {
        F::emit_quad_indices(c, state.clip, indices, count - centre, vertices);
        return;
    }
    const bool apart = ((flags & 0x6000) != 0 || (state.bits & 0x1000) != 0) && centre != 0;
    if (apart) {
        F::DrawState& d = c.draw_state;
        const std::uint8_t saved[3] = {d.fragment_shader, d.byte_12, d.blend_flags};
        if ((flags & 0x2000) != 0) {
            // Texture function 1 for a colour of 1, else 3; unit 1's image and coordinate codes cleared.
            d.fragment_shader = d.vertex_word == kColorOne ? 1 : 3;
            d.byte_12 = 0;
        } else if ((flags & 0x4000) != 0) {
            d.fragment_shader = 0;
        } else if ((d.blend_flags & 1) != 0) {
            d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
        }
        F::emit_quad_indices(c, state.clip, indices + (count - centre), centre, vertices);
        d.fragment_shader = saved[0], d.byte_12 = saved[1], d.blend_flags = saved[2];
        Rewind(c);
        c.array.vertex_count = vertices;
        F::emit_quad_indices(c, state.clip, indices, count - centre, vertices);
        return;
    }
    F::emit_quad_indices(c, state.clip, indices, count, vertices);
}

// The surround of a grid whose corner vertices are `a`, `b`, `d`, `e` in ring order, as they stand after the edges.
//@re D QuartzCore __ZN2CA3OGL19emit_nine_part_rectERNS0_7ContextERKNS0_9RectStateEPKdS7_PKfS9_S9_S9_jf
void Surround(F::GlassDrawContext& c, const Vertex& a, const Vertex& b, const Vertex& d, const Vertex& e, bool coloured) {
    double ring[4][4];
    const Vertex* corners[4] = {&a, &b, &d, &e};
    for (int i = 0; i < 4; ++i) {
        const Vertex& v = *corners[i];
        ring[i][0] = v.x, ring[i][1] = v.y, ring[i][2] = v.z, ring[i][3] = v.w;
    }
    F::emit_quad_surround(c, ring, coloured ? c.draw_state.vertex_word : 0);
    Rewind(c);
}

// A grid too large for the array's storage gets a store of its own for the draw.
//@re D QuartzCore __ZN2CA3OGL16emit_n_part_rectERNS0_7ContextERKNS0_9RectStateEjjPKdS7_PKfS9_S9_S9_j
class Storage {
public:
    Storage(F::GlassDrawContext& c, std::size_t count) : c_(c) {
        if (count <= c.array.vertex_capacity) return;
        own_.resize(count);
        saved_ = c.array.vertices, savedCapacity_ = c.array.vertex_capacity;
        c.array.vertices = own_.data(), c.array.vertex_capacity = count;
    }
    ~Storage() {
        if (own_.empty()) return;
        c_.array_flush();
        c_.array.vertices = saved_, c_.array.vertex_capacity = savedCapacity_, c_.array.vertex_count = 0;
    }
    Storage(const Storage&) = delete;
    Storage& operator=(const Storage&) = delete;

private:
    F::GlassDrawContext& c_;
    std::vector<Vertex> own_;
    Vertex* saved_ = nullptr;
    std::size_t savedCapacity_ = 0;
};

// The grid's vertices: point (xs[col], ys[row], 0, 1), texcoords per column and row, the colour, the callbacks, placed.
//@re D QuartzCore __ZN2CA3OGL16emit_n_part_rectERNS0_7ContextERKNS0_9RectStateEjjPKdS7_PKfS9_S9_S9_j
void Grid(F::GlassDrawContext& c, const F::RectState& state, Vertex* v, int cols, int rows, const double* xs, const double* ys,
          const float* s, const float* t, const float* u, const float* w) {
    const int count = cols * rows;
    std::vector<double> points(static_cast<std::size_t>(count) * 4);
    for (int row = 0; row < rows; ++row)
        for (int col = 0; col < cols; ++col) {
            const int i = row * cols + col;
            double* p = &points[static_cast<std::size_t>(i) * 4];
            p[0] = xs[col], p[1] = ys[row], p[2] = 0.0, p[3] = 1.0;
            v[i] = Vertex {};
            if (s != nullptr) v[i].s0 = s[col], v[i].t0 = t[row];
            if (u != nullptr) v[i].s1 = u[col], v[i].t1 = w[row];
            PutColor(v[i], c.draw_state.vertex_word);
        }
    if (state.prepare != nullptr) state.prepare(state, points.data(), v, count);
    Place(v, reinterpret_cast<double (*)[4]>(points.data()), count, *state.transform);
    if (state.finish != nullptr) state.finish(state, v, count);
}

} // namespace

//@re D QuartzCore __ZN2CA3OGL21transform_filter_bitsERKNS_9TransformERKNS_4Vec2IdEE
std::uint32_t TransformFilterBits(const F::Transform& t, double px, double py) {
    std::uint32_t bits = 0;
    if ((t.flags & F::Transform::kMatrix) == 0) {
        // The translation (+96, +104) off the grid, the uniform scale (+128) against each reference.
        const double tx = t.m[12], ty = t.m[13];
        const bool offX = std::fabs(RoundHalfAway(tx) - tx) >= 0.001;
        bits = offX ? 1 : 0;
        if (std::fabs(RoundHalfAway(ty) - ty) >= 0.001) bits = offX ? 9 : 8;
        return bits | ScaleBits(t.scale, px, 2, 4) | ScaleBits(t.scale, py, 0x10, 0x20);
    }
    // A matrix: m33 (+120) near 1 counts as 1; the translation over m33 off the grid when rectilinear, else 9; the
    // squared column norms over m33 squared against the references.
    const double m33 = t.m[15];
    const bool unit = std::fabs(m33 - 1.0) < 0.001;
    const double inverseSquared = unit ? 1.0 : 1.0 / (m33 * m33);
    const double inverse = unit ? 1.0 : 1.0 / m33;
    if (IsRectilinear(t)) {
        const double tx = t.m[12] * inverse, ty = t.m[13] * inverse;
        const bool offX = std::fabs(RoundHalfAway(tx) - tx) >= 0.001;
        bits = offX ? 1 : 0;
        if (std::fabs(RoundHalfAway(ty) - ty) >= 0.001) bits = offX ? 9 : 8;
    } else {
        bits = 9;
    }
    const double kx = (t.m[0] * t.m[0] + t.m[1] * t.m[1]) * inverseSquared;
    const double ky = (t.m[4] * t.m[4] + t.m[5] * t.m[5]) * inverseSquared;
    return bits | ScaleBits(kx, px, 2, 4) | ScaleBits(ky, py, 0x10, 0x20);
}

//@re D QuartzCore __ZN2CA3OGL16rect_filter_bitsERKNS_4RectERKNS_9TransformEjRKNS_4Vec2IdEE
std::uint32_t RectFilterBits(const F::Rect& rect, const F::Transform& transform, std::uint32_t bits, double px, double py) {
    if ((~bits & 9) == 0) return bits;
    double a[2] = {rect.x, rect.y}, b[2] = {rect.x + rect.w, rect.y + rect.h};
    // A whole translation at the reference scale (bits 0, references 1) leaves the corners where they are.
    if (!(bits == 0 && px == 1.0 && py == 1.0)) {
        double pa[4] = {a[0], a[1], 0.0, 1.0}, pb[4] = {b[0], b[1], 0.0, 1.0};
        F::apply_to_point4_in_place(transform, pa, 1);
        F::apply_to_point4_in_place(transform, pb, 1);
        a[0] = pa[0], a[1] = pa[1], b[0] = pb[0], b[1] = pb[1];
    }
    if ((bits & 1) == 0) {
        const double off = std::max(std::fabs(RoundHalfAway(a[0]) - a[0]), std::fabs(RoundHalfAway(b[0]) - b[0]));
        if (off >= 0.001) bits += 1;
    }
    if ((bits & 8) == 0) {
        const double off = std::max(std::fabs(RoundHalfAway(a[1]) - a[1]), std::fabs(RoundHalfAway(b[1]) - b[1]));
        if (off >= 0.001) bits |= 8;
    }
    return bits;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext25function_change_thresholdEv
double FunctionChangeThreshold(const F::GlassDrawContext& c) {
    // dbl_18E119998: image functions 10..16.
    constexpr double kThresholds[7] = {25600, 9216, 1764, 1764, 1048576, 9216, 1764};
    const auto of = [&](std::uint8_t f) { return f >= 10 && f <= 16 ? kThresholds[f - 10] : 1048576.0; };
    const double a = of(c.draw_state.vertex_shader), b = of(c.draw_state.byte_12);
    return a < b ? a : b;
}

//@re D QuartzCore __ZN2CA3OGL20clamp_nine_part_rectEPdS1_PfS2_S2_S2_
void ClampNinePartRect(double xs[4], double ys[4], float* s, float* t, float* u, float* v) {
    const auto axis = [](double* p, float* a, float* b) {
        if (!(p[1] > p[2])) return;
        const double m = static_cast<float>((p[1] + p[2]) * 0.5);
        const auto f = static_cast<float>((m - p[0]) / (p[1] - p[0]));
        p[1] = p[2] = m;
        for (float* q : {a, b}) {
            if (q == nullptr) continue;
            q[1] = std::fma(q[1] - q[0], f, q[0]);
            q[2] = std::fma(q[2] - q[3], f, q[3]);
        }
    };
    axis(xs, s, u);
    axis(ys, t, v);
}

//@re D QuartzCore __ZN2CA3OGL19emit_nine_part_rectERNS0_7ContextERKNS0_9RectStateEPKdS7_PKfS9_S9_S9_jf
void EmitNinePartRect(F::GlassDrawContext& c, const F::RectState& state, const double xs[4], const double ys[4], const float* s,
                      const float* t, const float* u, const float* v, std::uint32_t flags) {
    const bool skipped = (flags & 0x780000) != 0;
    const bool ordered = (flags >> 24) != 0;
    const int count = skipped && !ordered ? 20 : 16;
    FlushPending(c);
    if (static_cast<std::size_t>(count) > c.array.vertex_capacity) return;
    Vertex* p = c.array.vertices;
    Grid(c, state, p, 4, 4, xs, ys, s, t, u, v);
    const int floats = u != nullptr ? 4 : 2;
    const int first = static_cast<int>((flags >> 22) & 2);
    const bool skip[4] = {(flags & 0x80000) != 0, (flags & 0x100000) != 0, (flags & 0x200000) != 0, (flags & 0x400000) != 0};
    if (count == 20) {
        // adjust_skipped_corner_vertices_simple: 16..19 copy 0, 3, 15, 12; a skipped corner's two copies take its edge
        // neighbours' texcoords.
        p[16] = p[0], p[17] = p[3], p[18] = p[15], p[19] = p[12];
        if (skip[0]) TakeTexcoords(p, 0, 4, first, floats), TakeTexcoords(p, 16, 1, first, floats);
        if (skip[1]) TakeTexcoords(p, 3, 2, first, floats), TakeTexcoords(p, 17, 7, first, floats);
        if (skip[2]) TakeTexcoords(p, 12, 13, first, floats), TakeTexcoords(p, 19, 8, first, floats);
        if (skip[3]) TakeTexcoords(p, 15, 11, first, floats), TakeTexcoords(p, 18, 14, first, floats);
    }
    const std::uint8_t mask = state.edge_mask;
    if ((state.bits & 9) != 0 && (mask & 0xF) != 0) {
        const auto aa = [&](int a, int b) { AaAdjust(p[a], p[b]); };
        if (count == 16) {
            if (mask & 4) for (int col = 0; col < 4; ++col) aa(col, 4 + col);
            if (mask & 8) for (int col = 0; col < 4; ++col) aa(12 + col, 8 + col);
            if (mask & 1) for (int row = 0; row < 4; ++row) aa(4 * row, 4 * row + 1);
            if (mask & 2) for (int row = 0; row < 4; ++row) aa(4 * row + 3, 4 * row + 2);
        } else {
            const auto take = [&](int to, int from) { TakeTexcoords(p, to, from, first, floats); };
            if (mask & 4) {
                aa(16, 4), aa(1, 5), aa(3, 7), aa(16, 1);
                if (skip[0]) take(16, 1);
            }
            if (mask & 1) {
                aa(0, 4), aa(0, 1), aa(4, 5), aa(8, 9), aa(19, 13), aa(19, 8);
                if (skip[0]) take(0, 4);
                if (skip[2]) take(19, 8);
            }
            if (mask & 8) {
                aa(12, 13), aa(12, 8), aa(13, 9), aa(14, 10), aa(18, 11), aa(18, 14);
                if (skip[2]) take(12, 13);
                if (skip[3]) take(18, 14);
            }
            if (mask & 2) {
                aa(15, 11), aa(7, 6), aa(11, 10), aa(15, 14), aa(17, 2), aa(17, 7);
                if (skip[3]) take(15, 11);
                if (skip[1]) take(17, 7);
            }
            if (mask & 4) {
                aa(2, 6), aa(3, 2);
                if (skip[1]) take(3, 2);
            }
        }
    }
    if (ordered && skipped) {
        // The corner quads of `indices`, those whose order bit is set placed last from slot 12 down, then the edges and
        // the centre (0x18e10e240); all of it after the first corners is the centre.
        std::uint16_t indices[36];
        int front = 0, back = 12, late = 0;
        for (int q = 0; q < 4; ++q) {
            const bool last = (flags & kCornerOrderBit[q]) != 0;
            std::uint16_t* at = last ? indices + back : indices + front;
            if (last) back -= 4, ++late;
            else front += 4;
            std::copy_n(kNineIndices + 4 * q, 4, at);
        }
        std::copy_n(kNineIndices + 16, 20, indices + 16);
        EmitMeshWithCenter(c, state, indices, 36, 20 + 4 * static_cast<std::uint64_t>(late), 16, flags);
    } else if (skipped) {
        EmitMeshWithCenter(c, state, kNineSkippedIndices, 52, 4, 20, flags);
    } else {
        EmitMeshWithCenter(c, state, kNineIndices, 36, 4, 16, flags);
    }
    Rewind(c);
    if (F::need_transparent_source(c) || (flags & 0x8000) != 0) Surround(c, p[0], p[3], p[15], p[12], (flags & 0x8000) != 0);
}

//@re D QuartzCore __ZN2CA3OGL16emit_n_part_rectERNS0_7ContextERKNS0_9RectStateEjjPKdS7_PKfS9_S9_S9_j
void EmitNPartRect(F::GlassDrawContext& c, const F::RectState& state, int nx, int ny, const double* xs, const double* ys,
                   const float* s, const float* t, const float* u, const float* v, std::uint32_t flags) {
    if (nx == 3 && ny == 3) return EmitNinePartRect(c, state, xs, ys, s, t, u, v, flags);
    if (nx <= 0 || ny <= 0) return;
    const int cols = nx + 1, rows = ny + 1;
    const bool edges = (state.bits & 9) != 0 && (state.edge_mask & 0xF) != 0;
    const std::uint8_t mask = state.edge_mask;
    const bool surround = (flags >> 15) != 0 || F::need_transparent_source(c);
    FlushPending(c);
    if (cols * rows >= 1025) {
        // emit_n_part_rect_large: one strip of cells per row.
        Storage storage(c, static_cast<std::size_t>(2 * cols));
        Vertex corner[4];
        for (int row = 0; row < ny; ++row) {
            Vertex* p = c.array.vertices;
            const float* tt = t != nullptr ? t + row : nullptr;
            const float* vv = v != nullptr ? v + row : nullptr;
            Grid(c, state, p, cols, 2, xs, ys + row, s, tt, u, vv);
            if (edges && (mask & 4) && row == 0) for (int col = 0; col < cols; ++col) AaAdjust(p[col], p[cols + col]);
            if (edges && (mask & 8) && row == ny - 1) for (int col = 0; col < cols; ++col) AaAdjust(p[cols + col], p[col]);
            if (edges && (mask & 1)) AaAdjust(p[0], p[1]);
            if (edges && (mask & 2)) AaAdjust(p[nx], p[nx - 1]);
            std::vector<std::uint16_t> indices;
            const auto cell = [&](int col) {
                const auto a = static_cast<std::uint16_t>(col);
                indices.insert(indices.end(), {a, static_cast<std::uint16_t>(a + 1), static_cast<std::uint16_t>(cols + a + 1),
                                               static_cast<std::uint16_t>(cols + a)});
            };
            std::uint64_t centre = 0;
            if (row == 0 || row == ny - 1) {
                for (int col = 0; col < nx; ++col) cell(col);
            } else {
                cell(0);
                if (nx >= 2) cell(nx - 1);
                for (int col = 1; col <= nx - 2; ++col) cell(col), centre += 4;
            }
            if (row == 0) corner[0] = p[0], corner[1] = p[nx];
            if (row == ny - 1) corner[2] = p[cols + nx], corner[3] = p[cols];
            EmitMeshWithCenter(c, state, indices.data(), indices.size(), centre, static_cast<std::uint64_t>(2 * cols), flags);
            Rewind(c);
        }
        if (surround) Surround(c, corner[0], corner[1], corner[2], corner[3], (flags & 0x8000) != 0);
        return;
    }
    Storage storage(c, static_cast<std::size_t>(cols * rows));
    Vertex* p = c.array.vertices;
    Grid(c, state, p, cols, rows, xs, ys, s, t, u, v);
    if (edges) {
        if (mask & 4) for (int col = 0; col < cols; ++col) AaAdjust(p[col], p[cols + col]);
        if (mask & 8) for (int col = 0; col < cols; ++col) AaAdjust(p[ny * cols + col], p[(ny - 1) * cols + col]);
        if (mask & 1) for (int row = 0; row < rows; ++row) AaAdjust(p[row * cols], p[row * cols + 1]);
        if (mask & 2) for (int row = 0; row < rows; ++row) AaAdjust(p[row * cols + nx], p[row * cols + nx - 1]);
    }
    std::vector<std::uint16_t> indices;
    const auto cell = [&](int row, int col) {
        const auto a = static_cast<std::uint16_t>(row * cols + col);
        indices.insert(indices.end(), {a, static_cast<std::uint16_t>(a + 1), static_cast<std::uint16_t>(a + cols + 1),
                                       static_cast<std::uint16_t>(a + cols)});
    };
    for (int col = 0; col < nx; ++col) {
        cell(0, col);
        if (ny >= 2) cell(ny - 1, col);
    }
    for (int row = 1; row <= ny - 2; ++row) {
        cell(row, 0);
        if (nx >= 2) cell(row, nx - 1);
    }
    std::uint64_t centre = 0;
    for (int row = 1; row <= ny - 2; ++row)
        for (int col = 1; col <= nx - 2; ++col) cell(row, col), centre += 4;
    EmitMeshWithCenter(c, state, indices.data(), indices.size(), centre, static_cast<std::uint64_t>(cols * rows), flags);
    Rewind(c);
    if (surround) Surround(c, p[0], p[nx], p[ny * cols + nx], p[ny * cols], (flags & 0x8000) != 0);
}

namespace {

// aa_adjust_vertices over `count` pairs, `a` and `b` stepping by `stride` vertices.
//@own: the unrolled aa_adjust_vertices pair loops of the stroke emitters
void AaRun(Vertex* p, int a, int b, int stride, int count) {
    for (int i = 0; i < count; ++i) AaAdjust(p[a + i * stride], p[b + i * stride]);
}

// A vertex's texcoord pair of unit 0 (+16), unit 1 (+24) swapped as the stroke emitters swap them between their draws:
// 0 the two y, 1 the two pairs whole, 2 the two x.
//@re D QuartzCore __ZN2CA3OGL20emit_eight_part_rectERNS0_7ContextERKNS0_9RectStateEPKdS7_PKfS9_S9_S9_j
void SwapTexcoords(Vertex* p, int count, int what) {
    for (int i = 0; i < count; ++i) {
        Vertex& v = p[i];
        if (what == 0) {
            std::swap(v.t0, v.t1);
        } else if (what == 1) {
            std::swap(v.s0, v.s1);
            std::swap(v.t0, v.t1);
        } else {
            std::swap(v.s0, v.s1);
        }
    }
}

// adjust_skipped_corner_vertices_simple for an n by n grid: the four copies of the corners at n * n, and each skipped
// corner's two vertices given its edge neighbours' texcoords from float `first` to `floats`.
//@re D QuartzCore __ZN2CA3OGL37adjust_skipped_corner_vertices_simpleEPdPNS0_6VertexEjPfj
void SkippedCornersSimple(Vertex* p, int n, int floats, std::uint32_t flags) {
    const int extra = n * n, last = n * n - 1, bottom = n * (n - 1);
    p[extra] = p[0], p[extra + 1] = p[n - 1], p[extra + 2] = p[last], p[extra + 3] = p[bottom];
    const int first = static_cast<int>((flags >> 22) & 2);
    if ((flags & 0x80000) != 0) TakeTexcoords(p, 0, n, first, floats), TakeTexcoords(p, extra, 1, first, floats);
    if ((flags & 0x100000) != 0) TakeTexcoords(p, n - 1, n - 2, first, floats), TakeTexcoords(p, extra + 1, 2 * n - 1, first, floats);
    if ((flags & 0x400000) != 0) TakeTexcoords(p, last, last - n, first, floats), TakeTexcoords(p, extra + 2, last - 1, first, floats);
    if ((flags & 0x200000) != 0) TakeTexcoords(p, bottom, bottom + 1, first, floats), TakeTexcoords(p, extra + 3, n * (n - 2), first, floats);
}

// The three draws of the eight- and twenty-four-part strokes: the outer cells with the coordinates as stored, the
// horizontal edges with texcoord0's and texcoord1's y swapped, the vertical edges with the two pairs swapped whole; the x
// swap puts them back.
//@re D QuartzCore __ZN2CA3OGL20emit_eight_part_rectERNS0_7ContextERKNS0_9RectStateEPKdS7_PKfS9_S9_S9_j
void StrokeDraws(F::GlassDrawContext& c, const F::RectState& state, Vertex* p, int vertices, const std::uint16_t* outer,
                 std::uint64_t outerCount, const std::uint16_t* edges0, const std::uint16_t* edges1) {
    F::emit_quad_indices(c, state.clip, outer, outerCount, static_cast<std::uint64_t>(vertices));
    Rewind(c);
    SwapTexcoords(p, vertices, 0);
    F::emit_quad_indices(c, state.clip, edges0, 8, static_cast<std::uint64_t>(vertices));
    Rewind(c);
    SwapTexcoords(p, vertices, 1);
    F::emit_quad_indices(c, state.clip, edges1, 8, static_cast<std::uint64_t>(vertices));
    Rewind(c);
    SwapTexcoords(p, vertices, 2);
}

// The index tables of the stroke emitters (re bytes QuartzCore at the addresses NinePartRect26B131.md names).
constexpr std::uint16_t kEightCorner[16] = {0, 1, 5, 4, 2, 3, 7, 6, 8, 9, 13, 12, 10, 11, 15, 14};
constexpr std::uint16_t kEightSkippedCorner[32] = {0, 5, 4, 0, 16, 1, 5, 16, 3, 6, 2, 3, 17, 7, 6, 17,
                                                  15, 10, 11, 15, 18, 14, 10, 18, 12, 9, 13, 12, 19, 8, 9, 19};
constexpr std::uint16_t kEightEdge0[8] = {1, 2, 6, 5, 9, 10, 14, 13};
constexpr std::uint16_t kEightEdge1[8] = {4, 5, 9, 8, 6, 7, 11, 10};
constexpr std::uint16_t kTwentyFourOuter[80] = {
    0,  1,  7,  6,  1,  2,  8,  7,  2,  3,  9,  8,  3,  4,  10, 9,  4,  5,  11, 10, 6,  7,  13, 12, 7,  8,  14, 13, 9,  10, 16, 15,
    10, 11, 17, 16, 12, 13, 19, 18, 16, 17, 23, 22, 18, 19, 25, 24, 19, 20, 26, 25, 21, 22, 28, 27, 22, 23, 29, 28, 24, 25, 31, 30,
    25, 26, 32, 31, 26, 27, 33, 32, 27, 28, 34, 33, 28, 29, 35, 34};
constexpr std::uint16_t kTwentyFourSkippedOuter[96] = {
    0,  7,  6,  0,  36, 1,  7,  36, 5,  10, 4,  5,  37, 11, 10, 37, 35, 28, 29, 35, 38, 34, 28, 38, 30, 25, 31, 30, 39, 24, 25, 39,
    1,  2,  8,  7,  2,  3,  9,  8,  3,  4,  10, 9,  6,  7,  13, 12, 7,  8,  14, 13, 9,  10, 16, 15, 10, 11, 17, 16, 12, 13, 19, 18,
    16, 17, 23, 22, 18, 19, 25, 24, 19, 20, 26, 25, 21, 22, 28, 27, 22, 23, 29, 28, 25, 26, 32, 31, 26, 27, 33, 32, 27, 28, 34, 33};
constexpr std::uint16_t kTwentyFourInner0[8] = {8, 9, 15, 14, 20, 21, 27, 26};
constexpr std::uint16_t kTwentyFourInner1[8] = {13, 14, 20, 19, 15, 16, 22, 21};
constexpr std::uint16_t kTwentyIndices[80] = {
    0,  1,  7,  6,  1,  2,  8,  7,  2,  3,  9,  8,  3,  4,  10, 9,  4,  5,  11, 10, 6,  7,  13, 12, 7,  8,  14, 13, 15, 9,  10, 16,
    10, 11, 17, 16, 12, 13, 19, 18, 16, 17, 23, 22, 18, 19, 25, 24, 25, 19, 20, 26, 21, 22, 28, 27, 22, 23, 29, 28, 24, 25, 31, 30,
    25, 26, 32, 31, 26, 27, 33, 32, 27, 28, 34, 33, 28, 29, 35, 34};
constexpr std::uint16_t kRingIndices[112] = {
    0,  1,  9,  8,  1,  2,  10, 9,  2,  3,  11, 10, 8,  9,  17, 16, 9,  10, 18, 17, 16, 17, 25, 24, 4,  5,  13, 12, 5,  6,  14, 13,
    6,  7,  15, 14, 14, 22, 21, 13, 14, 15, 23, 22, 22, 23, 31, 30, 38, 39, 47, 46, 45, 46, 54, 53, 46, 47, 55, 54, 52, 53, 61, 60,
    53, 54, 62, 61, 54, 55, 63, 62, 32, 33, 41, 40, 40, 41, 49, 48, 49, 41, 42, 50, 48, 49, 57, 56, 49, 50, 58, 57, 50, 51, 59, 58,
    3,  4,  12, 11, 24, 25, 33, 32, 30, 31, 39, 38, 51, 52, 60, 59};
constexpr std::uint16_t kRingSkippedIndices[144] = {
    0,  9,  8,  8,  64, 1,  68, 64, 1,  2,  10, 68, 2,  3,  11, 10, 8,  9,  17, 16, 9,  18, 17, 17, 68, 10, 18, 68, 16, 17, 25, 24,
    4,  5,  13, 12, 5,  6,  14, 13, 7,  14, 6,  7,  65, 15, 69, 65, 14, 21, 13, 14, 69, 22, 21, 69, 69, 15, 23, 22, 22, 23, 31, 30,
    38, 39, 47, 46, 54, 45, 46, 54, 70, 53, 45, 70, 46, 47, 55, 54, 52, 53, 61, 60, 53, 70, 62, 61, 63, 54, 55, 63, 66, 62, 70, 66,
    32, 33, 41, 40, 40, 41, 71, 48, 49, 42, 50, 49, 71, 41, 42, 71, 56, 49, 57, 56, 67, 48, 71, 67, 49, 50, 58, 57, 50, 51, 59, 58,
    3,  4,  12, 11, 24, 25, 33, 32, 30, 31, 39, 38, 51, 52, 60, 59};

} // namespace

//@re D QuartzCore __ZN2CA3OGL20emit_eight_part_rectERNS0_7ContextERKNS0_9RectStateEPKdS7_PKfS9_S9_S9_j
void EmitEightPartRect(F::GlassDrawContext& c, const F::RectState& state, const double xs[4], const double ys[4], const float s[4],
                       const float t[4], const float u[4], const float v[4], std::uint32_t flags) {
    const bool skipped = (flags & 0x780000) != 0;
    const int count = skipped ? 20 : 16;
    FlushPending(c);
    if (static_cast<std::size_t>(count) > c.array.vertex_capacity) return;
    Vertex* p = c.array.vertices;
    Grid(c, state, p, 4, 4, xs, ys, s, t, u, v);
    if (skipped) SkippedCornersSimple(p, 4, 4, flags);
    if ((state.bits & 9) != 0) {
        const std::uint8_t mask = state.edge_mask;
        if ((mask & 0xF) != 0) {
            if (mask & 4) AaRun(p, 0, 4, 1, 4);
            if (mask & 8) AaRun(p, 12, 8, 1, 4);
            if (mask & 1) AaRun(p, 0, 1, 4, 4);
            if (mask & 2) AaRun(p, 3, 2, 4, 4);
        }
        AaRun(p, 5, 1, 1, 2);
        AaRun(p, 9, 13, 1, 2);
        AaRun(p, 5, 4, 4, 2);
        AaRun(p, 6, 7, 4, 2);
    }
    const bool surround = F::need_transparent_source(c) || (flags & 0x8000) != 0;
    if (skipped) StrokeDraws(c, state, p, count, kEightSkippedCorner, 32, kEightEdge0, kEightEdge1);
    else StrokeDraws(c, state, p, count, kEightCorner, 16, kEightEdge0, kEightEdge1);
    if (surround) Surround(c, p[0], p[3], p[15], p[12], (flags & 0x8000) != 0);
}

//@re D QuartzCore __ZN2CA3OGL25emit_twenty_four_part_rectERNS0_7ContextERKNS0_9RectStateEPKdS7_PKfS9_S9_S9_j
void EmitTwentyFourPartRect(F::GlassDrawContext& c, const F::RectState& state, const double xs[6], const double ys[6],
                            const float s[6], const float t[6], const float u[6], const float v[6], std::uint32_t flags) {
    const bool skipped = (flags & 0x780000) != 0;
    const int count = skipped ? 40 : 36;
    FlushPending(c);
    if (static_cast<std::size_t>(count) > c.array.vertex_capacity) return;
    Vertex* p = c.array.vertices;
    Grid(c, state, p, 6, 6, xs, ys, s, t, u, v);
    if (skipped) SkippedCornersSimple(p, 6, 4, flags);
    if ((state.bits & 9) != 0) {
        // The edge mask is not tested: the four edges of the grid and the inner pairs (TST at 0x18e011e08).
        AaRun(p, 0, 6, 1, 6);
        AaRun(p, 30, 24, 1, 6);
        AaRun(p, 0, 1, 6, 6);
        AaRun(p, 5, 4, 6, 6);
        AaRun(p, 14, 8, 1, 2);
        AaRun(p, 20, 26, 1, 2);
        AaRun(p, 14, 13, 6, 2);
        AaRun(p, 15, 16, 6, 2);
    }
    const bool surround = F::need_transparent_source(c) || (flags & 0x8000) != 0;
    if (skipped) StrokeDraws(c, state, p, count, kTwentyFourSkippedOuter, 96, kTwentyFourInner0, kTwentyFourInner1);
    else StrokeDraws(c, state, p, count, kTwentyFourOuter, 80, kTwentyFourInner0, kTwentyFourInner1);
    if (surround) Surround(c, p[0], p[5], p[35], p[30], (flags & 0x8000) != 0);
}

//@re D QuartzCore __ZN2CA3OGL21emit_twenty_part_rectERNS0_7ContextERKNS0_9RectStateEPKdS7_PKfS9_S9_S9_jf
void EmitTwentyPartRect(F::GlassDrawContext& c, const F::RectState& state, const double xs[6], const double ys[6], const float s[6],
                        const float t[6], const float u[6], const float v[6], std::uint32_t flags) {
    FlushPending(c);
    if (36 > c.array.vertex_capacity) return;
    Vertex* p = c.array.vertices;
    Grid(c, state, p, 6, 6, xs, ys, s, t, u, v);
    if ((state.bits & 9) != 0) {
        const std::uint8_t mask = state.edge_mask;
        if ((mask & 0xF) != 0) {
            if (mask & 4) AaRun(p, 0, 6, 1, 6);
            if (mask & 8) AaRun(p, 30, 24, 1, 6);
            if (mask & 1) AaRun(p, 0, 1, 6, 6);
            if (mask & 2) AaRun(p, 5, 4, 6, 6);
        }
        if ((mask & 0xF0) != 0) {
            AaRun(p, 8, 2, 1, 2);
            AaRun(p, 26, 32, 1, 2);
            AaRun(p, 13, 12, 6, 2);
            AaRun(p, 16, 17, 6, 2);
        }
    }
    const bool surround = F::need_transparent_source(c) || (flags & 0x8000) != 0;
    F::emit_quad_indices(c, state.clip, kTwentyIndices, 80, 36);
    Rewind(c);
    if (surround) Surround(c, p[0], p[5], p[35], p[30], (flags & 0x8000) != 0);
}

// The 8 by 8 grid stroke_round_rect draws itself for a curved corner: 64 vertices, 72 with skipped corners.
//@re D QuartzCore __ZN2CA3OGL17stroke_round_rectERNS0_7ContextERKNS0_9RectStateEddjj
void EmitStrokeRing(F::GlassDrawContext& c, const F::RectState& state, const double xs[8], const double ys[8], const float s[8],
                    const float t[8], const float u[8], const float v[8], std::uint32_t flags) {
    const bool skipped = (flags & 0x780000) != 0;
    const int count = skipped ? 72 : 64;
    FlushPending(c);
    if (static_cast<std::size_t>(count) > c.array.vertex_capacity) return;
    Vertex* p = c.array.vertices;
    Grid(c, state, p, 8, 8, xs, ys, s, t, u, v);
    if (skipped) {
        // adjust_skipped_corner_vertices (0x18e00ecf4) over ring 0 span 3 (slots 64..67) and ring 1 span 1 (68..71).
        for (const std::array<int, 3> ring : {std::array<int, 3> {0, 3, 64}, std::array<int, 3> {1, 1, 68}}) {
            const int r = ring[0], span = ring[1], slot = ring[2], q = 7 - r;
            const auto at = [](int row, int col) { return 8 * row + col; };
            p[slot] = p[at(r, r)], p[slot + 1] = p[at(r, q)], p[slot + 2] = p[at(q, q)], p[slot + 3] = p[at(q, r)];
            const auto take = [&](int to, int from) { TakeTexcoords(p, to, from, 0, 4); };
            if ((flags & 0x80000) != 0) {
                for (int k = 1; k < span; ++k) take(at(r + k, r), at(r + span, r)), take(at(r, r + k), at(r, r + span));
                take(at(r, r), at(r + span, r)), take(slot, at(r, r + span));
            }
            if ((flags & 0x100000) != 0) {
                for (int k = 1; k < span; ++k) take(at(r, q - k), at(r, q - span)), take(at(r + k, q), at(r + span, q));
                take(at(r, q), at(r, q - span)), take(slot + 1, at(r + span, q));
            }
            if ((flags & 0x400000) != 0) {
                for (int k = 1; k < span; ++k) take(at(q - k, q), at(q - span, q)), take(at(q, q - k), at(q, q - span));
                take(at(q, q), at(q - span, q)), take(slot + 2, at(q, q - span));
            }
            if ((flags & 0x200000) != 0) {
                for (int k = 1; k < span; ++k) take(at(q, r + k), at(q, r + span)), take(at(q - k, r), at(q - span, r));
                take(at(q, r), at(q, r + span)), take(slot + 3, at(q - span, r));
            }
        }
    }
    if ((state.bits & 9) != 0) {
        const std::uint8_t mask = state.edge_mask;
        if ((mask & 0xF) != 0) {
            if (skipped) {
                if (mask & 4) {
                    AaRun(p, 64, 8, 0, 1), AaRun(p, 1, 68, 0, 1), AaRun(p, 2, 10, 1, 4), AaRun(p, 7, 15, 0, 1), AaRun(p, 64, 1, 0, 1);
                    if (flags & 0x80000) TakeTexcoords(p, 64, 1, 0, 4);
                }
                if (mask & 1) {
                    AaRun(p, 0, 8, 0, 1), AaRun(p, 0, 1, 8, 6), AaRun(p, 48, 71, 0, 1), AaRun(p, 67, 57, 0, 1), AaRun(p, 67, 48, 0, 1);
                    if (flags & 0x80000) TakeTexcoords(p, 0, 8, 0, 4);
                    if (flags & 0x200000) TakeTexcoords(p, 67, 48, 0, 4);
                }
                if (mask & 8) {
                    AaRun(p, 56, 57, 0, 1), AaRun(p, 56, 48, 1, 6), AaRun(p, 62, 70, 0, 1), AaRun(p, 66, 55, 0, 1), AaRun(p, 66, 62, 0, 1);
                    if (flags & 0x200000) TakeTexcoords(p, 56, 57, 0, 4);
                    if ((flags & 0x400000) != 0) TakeTexcoords(p, 66, 62, 0, 4);
                }
                if (mask & 2) {
                    AaRun(p, 63, 55, 0, 1), AaRun(p, 23, 22, 8, 6), AaRun(p, 15, 69, 0, 1), AaRun(p, 65, 6, 0, 1), AaRun(p, 65, 15, 0, 1);
                    if ((flags & 0x400000) != 0) TakeTexcoords(p, 63, 55, 0, 4);
                    if (flags & 0x100000) TakeTexcoords(p, 65, 15, 0, 4);
                }
                if (mask & 4) {
                    AaRun(p, 6, 14, 0, 1), AaRun(p, 7, 6, 0, 1);
                    if (flags & 0x100000) TakeTexcoords(p, 7, 6, 0, 4);
                }
            } else {
                if (mask & 4) AaRun(p, 0, 8, 1, 8);
                if (mask & 8) AaRun(p, 56, 48, 1, 8);
                if (mask & 1) AaRun(p, 0, 1, 8, 8);
                if (mask & 2) AaRun(p, 7, 6, 8, 8);
            }
        }
        AaRun(p, 10, 2, 1, 4);
        AaRun(p, 50, 58, 1, 4);
        AaRun(p, 17, 16, 8, 4);
        AaRun(p, 22, 23, 8, 4);
    }
    if (skipped) F::emit_quad_indices(c, state.clip, kRingSkippedIndices, 144, 72);
    else F::emit_quad_indices(c, state.clip, kRingIndices, 112, 64);
    Rewind(c);
}

//@re D QuartzCore __ZN2CA3OGL24rect_nine_part_source_xyERKNS_4RectERKNS_9TransformEPdS7_S6_
double RectNinePartSourceXy(const F::Rect& r, const F::Transform& m, double xs[4], double ys[4]) {
    // get_scale_recip: one over the lengths of rows 0 and 1, squared lengths over m33 squared when it is not 1, exactly 1
    // when both are 1; without a matrix +136 for both.
    double rx, ry;
    if ((m.flags & F::Transform::kMatrix) != 0) {
        double k0 = m.m[0] * m.m[0] + m.m[1] * m.m[1], k1 = m.m[4] * m.m[4] + m.m[5] * m.m[5];
        if (m.m[15] != 1.0) {
            const double f = 1.0 / (m.m[15] * m.m[15]);
            k0 *= f, k1 *= f;
        }
        if (k1 == 1.0 && k0 == 1.0) rx = ry = 1.0;
        else rx = 1.0 / std::sqrt(k0), ry = 1.0 / std::sqrt(k1);
    } else {
        rx = ry = m.scale_recip;
    }
    const double dx = std::min(2.0 * rx, r.w * 0.5), dy = std::min(2.0 * ry, r.h * 0.5);
    xs[0] = r.x, xs[1] = r.x + dx, xs[2] = (r.w + r.x) - dx, xs[3] = r.w + r.x;
    ys[0] = r.y, ys[1] = r.y + dy, ys[2] = (r.h + r.y) - dy, ys[3] = r.h + r.y;
    return (r.h * r.w) / (ry * rx);
}

//@re D QuartzCore __ZN2CA3OGL9fill_rectERNS0_7ContextERKNS0_9RectStateE
void FillRect(Frame& c, const F::RectState& state) {
    F::DrawState& d = c.draw_state;
    const F::Rect& r = *state.rect;
    const F::Transform& m = *state.transform;
    const bool edges = (state.bits & 9) != 0 && (state.edge_mask & 0xF) != 0;
    if (!edges && (state.bits & 0x20000) == 0) {
        d.fragment_shader = 0;
        F::emit_one_part_rect(c, state, nullptr, nullptr, 0);
        Rewind(c);
        return;
    }
    if (!(r.w > 0.0) || !(r.h > 0.0)) return;
    const bool rectilinear = (m.flags & F::Transform::kMatrix) == 0 || IsRectilinear(m);
    if (rectilinear && state.prepare == nullptr && state.finish == nullptr) {
        F::Rect moved = r;
        moved.apply_transform(m);
        d.fragment_shader = 0;
        FlushPending(c);
        const double x0 = moved.x, y0 = moved.y, x1 = moved.x + moved.w, y1 = moved.y + moved.h;
        F::Bounds box;
        const double fx = std::max(std::floor(x0), -536870911.0), fy = std::max(std::floor(y0), -536870911.0);
        const double cx = std::min(std::ceil(x1), 536870912.0), cy = std::min(std::ceil(y1), 536870912.0);
        box.x = static_cast<std::int32_t>(fx), box.y = static_cast<std::int32_t>(fy);
        box.w = static_cast<std::int32_t>(cx - fx), box.h = static_cast<std::int32_t>(cy - fy);
        const std::uint64_t colour = d.vertex_word;
        const bool blended = (d.blend_flags & 1) != 0;
        const auto quad = [&](double a, double b, double e, double f, std::uint64_t word) {
            c.MakeRoom();
            c.array_rect(static_cast<float>(a), static_cast<float>(b), static_cast<float>(e), static_cast<float>(f));
            Vertex* v = c.array.vertices + c.array.vertex_count - 4;
            for (int i = 0; i < 4; ++i) PutColor(v[i], word);
        };
        // Each rectangle of the clip walk inside the box.
        const auto walk = [&](auto&& emit) {
            F::ClippedArray quads;
            quads.context = &c;
            quads.clip = c.gstate->clip;
            quads.flags = 0x100;
            quads.limit = &box;
            c.clipped_array_start(quads);
            F::Bounds rect;
            while (c.clipped_array_next_rect(quads, rect)) emit();
            Rewind(c);
        };
        const std::uint8_t mask = state.edge_mask;
        double outer[4];   // the rectangle drawn, for the surround
        if ((mask & 0xF) != 0) {
            double ox0 = (mask & 1) ? std::floor(x0) : std::round(x0), ix0 = (mask & 1) ? std::ceil(x0) : std::round(x0);
            double ox1 = (mask & 2) ? std::ceil(x1) : std::round(x1), ix1 = (mask & 2) ? std::floor(x1) : std::round(x1);
            double oy0 = (mask & 4) ? std::floor(y0) : std::round(y0), iy0 = (mask & 4) ? std::ceil(y0) : std::round(y0);
            double oy1 = (mask & 8) ? std::ceil(y1) : std::round(y1), iy1 = (mask & 8) ? std::floor(y1) : std::round(y1);
            // The covered fractions of the three columns and rows; a one-pixel span takes its width as its middle.
            double fxs[3] = {ix0 - x0, 1.0, x1 - ix1}, fys[3] = {iy0 - y0, 1.0, y1 - iy1};
            outer[0] = ox0, outer[1] = oy0, outer[2] = ox1, outer[3] = oy1;
            const bool onePixelX = (mask & 3) == 3 && ox1 - ox0 == 1.0;
            const bool onePixelY = (mask & 12) == 12 && oy1 - oy0 == 1.0;
            if (onePixelX) ix0 = ox0, ix1 = ox1, fxs[1] = x1 - x0;
            if (onePixelY) iy0 = oy0, iy1 = oy1, fys[1] = y1 - y0;
            const double xsL[4] = {ox0, ix0, ix1, ox1}, ysL[4] = {oy0, iy0, iy1, oy1};
            const bool innerFirst = blended && (state.bits & 0x1000) != 0 && !onePixelX && !onePixelY;
            if (innerFirst && ix1 > ix0 && iy1 > iy0) {
                d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
                walk([&] { quad(ix0, iy0, ix1, iy1, colour); });
                d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
            }
            walk([&] {
                for (int row = 0; row < 3; ++row)
                    for (int col = 0; col < 3; ++col) {
                        if (innerFirst && row == 1 && col == 1) continue;
                        if (!(xsL[col + 1] > xsL[col]) || !(ysL[row + 1] > ysL[row])) continue;
                        const double k = fxs[col] * fys[row];
                        quad(xsL[col], ysL[row], xsL[col + 1], ysL[row + 1], k == 1.0 ? colour : ScaledColor(colour, static_cast<float>(k)));
                    }
            });
        } else {
            const bool out = (state.bits & 0x20000) != 0;
            const double a = out ? std::floor(x0 + 0.001) : std::round(x0), b = out ? std::floor(y0 + 0.001) : std::round(y0);
            const double e = out ? std::ceil(x1 - 0.001) : std::round(x1), f = out ? std::ceil(y1 - 0.001) : std::round(y1);
            outer[0] = a, outer[1] = b, outer[2] = e, outer[3] = f;
            const bool opaque = blended && (state.bits & 0x1000) != 0;
            if (opaque) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
            walk([&] { quad(a, b, e, f, colour); });
            if (opaque) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
        }
        if (F::need_transparent_source(c) || (state.bits & 0x8000) != 0) {
            const double ring[4][4] = {{outer[0], outer[1], 0.0, 1.0}, {outer[2], outer[1], 0.0, 1.0},
                                       {outer[2], outer[3], 0.0, 1.0}, {outer[0], outer[3], 0.0, 1.0}};
            F::emit_quad_surround(c, ring, (state.bits & 0x8000) != 0 ? colour : 0);
            Rewind(c);
        }
        return;
    }
    // Any other transform, or callbacks: the square coverage over a nine-part grid with two-pixel edge cells.
    d.fragment_shader = d.vertex_word == kColorOne ? 1 : 3;
    d.byte_12 = 0;
    float range[2];
    c.BindSquare(0, range);
    double xs[4], ys[4];
    const double area = RectNinePartSourceXy(r, m, xs, ys);
    const float lo = range[0], hi = range[1], mid = std::fma(hi - lo, 0.5f, lo);
    const std::uint8_t mask = state.edge_mask;
    const float s[4] = {(mask & 1) ? lo : mid, mid, mid, (mask & 2) ? hi : mid};
    const float t[4] = {(mask & 4) ? lo : mid, mid, mid, (mask & 8) ? hi : mid};
    EmitNinePartRect(c, state, xs, ys, s, t, nullptr, nullptr, area >= FunctionChangeThreshold(c) ? 0x4000u : 0u);
    d.vertex_shader = 0;   // unbind_image(0)
    d.fragment_shader = 0;
}

//@re D QuartzCore __ZN2CA3OGL15fill_color_rectERNS0_7ContextERKNS0_9RectStateEj
void FillColorRect(Frame& c, const F::RectState& state, std::uint32_t rgba) {
    F::DrawState& d = c.draw_state;
    std::uint64_t word = 0;
    for (int i = 0; i < 4; ++i) {
        const auto byte = static_cast<std::uint8_t>(rgba >> (24 - 8 * i));
        word |= std::uint64_t {HalfOf(static_cast<float>(byte) * 0.003921569f)} << (16 * i);
    }
    const std::uint64_t savedWord = d.vertex_word;
    const std::uint8_t savedBlend = d.blend, savedFlags = d.blend_flags;
    d.vertex_word = word;
    d.blend = 3;
    if (!((rgba & 0xFF) == 0xFF && state.bits == 0)) d.blend_flags = static_cast<std::uint8_t>(d.blend_flags | 1u);
    FillRect(c, state);
    d.vertex_word = savedWord, d.blend = savedBlend, d.blend_flags = savedFlags;
}

//@re D QuartzCore __ZN2CA3OGL13fill_rect_texERNS0_7ContextERKNS0_9RectStateEPKf
void FillRectTex(Frame& c, const F::RectState& state, const float q[4]) {
    F::DrawState& d = c.draw_state;
    const F::Transform& m = *state.transform;
    const bool edges = (state.bits & 9) != 0 && (state.edge_mask & 0xF) != 0;
    if (!edges && (state.bits & 0x20000) == 0) {
        // One quad at the rectangle's own corners, the texels through the bound filter.
        d.fragment_shader = d.vertex_word == kColorOne ? 1 : 3;
        F::emit_one_part_rect(c, state, q, nullptr, 0);
        Rewind(c);
        return;
    }
    const F::Rect& r = *state.rect;
    const std::uint8_t mask = state.edge_mask;
    if ((m.flags & 0x1F) != 0 || state.prepare != nullptr || state.finish != nullptr) {
        // A scale, a rotation, callbacks: texture function 5 with the square coverage on unit 1.
        d.fragment_shader = 5;
        float range[2];
        c.BindSquare(1, range);
        double xs[4], ys[4];
        const double area = RectNinePartSourceXy(r, m, xs, ys);
        const auto iw = static_cast<double>(static_cast<float>(1.0 / r.w));
        const auto ih = static_cast<double>(static_cast<float>(1.0 / r.h));
        float s[4], t[4];
        s[0] = q[0], s[3] = q[2], t[0] = q[1], t[3] = q[3];
        for (int i = 1; i <= 2; ++i) {
            s[i] = std::fma(static_cast<float>((xs[i] - xs[0]) * iw), q[2] - q[0], q[0]);
            t[i] = std::fma(static_cast<float>((ys[i] - ys[0]) * ih), q[3] - q[1], q[1]);
        }
        const float lo = range[0], hi = range[1], mid = std::fma(hi - lo, 0.5f, lo);
        const float u[4] = {(mask & 1) ? lo : mid, mid, mid, (mask & 2) ? hi : mid};
        const float v[4] = {(mask & 4) ? lo : mid, mid, mid, (mask & 8) ? hi : mid};
        EmitNinePartRect(c, state, xs, ys, s, t, u, v, area >= FunctionChangeThreshold(c) ? 0x2000u : 0u);
        d.byte_12 = 0;   // unbind_image(null, 1)
        d.fragment_shader = 0;
        return;
    }
    // A translation: the rectangle moved to the target.
    const double x0 = r.x + m.m[12], y0 = r.y + m.m[13], x1 = x0 + r.w, y1 = y0 + r.h;
    // Per edge with its bit floor / ceil, without it the coordinate rounded half away from zero (FRINTA).
    const double ox0 = (mask & 1) ? std::floor(x0) : RoundHalfAway(x0), ix0 = (mask & 1) ? std::ceil(x0) : RoundHalfAway(x0);
    const double ox1 = (mask & 2) ? std::ceil(x1) : RoundHalfAway(x1), ix1 = (mask & 2) ? std::floor(x1) : RoundHalfAway(x1);
    const double oy0 = (mask & 4) ? std::floor(y0) : RoundHalfAway(y0), iy0 = (mask & 4) ? std::ceil(y0) : RoundHalfAway(y0);
    const double oy1 = (mask & 8) ? std::ceil(y1) : RoundHalfAway(y1), iy1 = (mask & 8) ? std::floor(y1) : RoundHalfAway(y1);
    const double xsL[4] = {ox0, ix0, ix1, ox1}, ysL[4] = {oy0, iy0, iy1, oy1};
    const double fxs[3] = {ix0 - x0, 1.0, x1 - ix1}, fys[3] = {iy0 - y0, 1.0, y1 - iy1};
    // The texture coordinates moved in proportion to the drawn edges.
    const auto sAt = [&](double x) { return static_cast<float>(q[0] + (q[2] - q[0]) * ((x - x0) / (x1 - x0))); };
    const auto tAt = [&](double y) { return static_cast<float>(q[1] + (q[3] - q[1]) * ((y - y0) / (y1 - y0))); };
    d.fragment_shader = 3;
    FlushPending(c);
    const std::uint64_t colour = d.vertex_word;
    for (int row = 0; row < 3; ++row)
        for (int col = 0; col < 3; ++col) {
            if (!(xsL[col + 1] > xsL[col]) || !(ysL[row + 1] > ysL[row])) continue;
            const double k = fxs[col] * fys[row];
            c.array_rect(static_cast<float>(xsL[col]), static_cast<float>(ysL[row]), static_cast<float>(xsL[col + 1]),
                         static_cast<float>(ysL[row + 1]));
            Vertex* v = c.array.vertices + c.array.vertex_count - 4;
            const double vx[4] = {xsL[col], xsL[col + 1], xsL[col + 1], xsL[col]};
            const double vy[4] = {ysL[row], ysL[row], ysL[row + 1], ysL[row + 1]};
            for (int i = 0; i < 4; ++i) {
                v[i].s0 = sAt(vx[i]), v[i].t0 = tAt(vy[i]);
                PutColor(v[i], k == 1.0 ? colour : ScaledColor(colour, static_cast<float>(k)));
            }
        }
    c.array_flush();
    Rewind(c);
}

} // namespace Glassier::Render
