#include "Material/Filter/OnePartRect.h"

#include "Material/Filter/SdfBounds.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>

// Read from 26B131's listings (re asm QuartzCore 0x18dd609d0, 0x18dd60cf4, 0x18dd49034, 0x18dd49254, 0x18dd8d48c,
// 0x18dd618c8; Glassier-Evidence Notes/QuartzCore/OnePartRect26B131.md). Same arithmetic, same order, same float and
// double types as the reading: FMADD and FMLA are fused (std::fma), FCVT narrows a double to a float.

namespace Glassier::Material::Filter {

namespace {

// The (z, w) of a vertex emit_quad writes: the floats (0, 1), qword_18e116b98.
constexpr float kZ = 0.0f;
constexpr float kW = 1.0f;

// emit_quad's room for one quad (0x18dd60e40..0x18dd60ebc and the same at 0x18dd60fdc, 0x18dd61144): when four more
// vertices pass the capacity, or the indices of a quad pass a non-zero index capacity, the array is flushed and
// rewound (the flushed mark 0x20 set, the cursor at the index storage, the count 0, the capacity 0x200,
// xmmword_18e117e40) and the quad starts at vertex 0. Returns the first vertex of the quad; the count grows by four.
//@re D QuartzCore __ZN2CA3OGL9emit_quadERNS0_7ContextEPKdRKNS_6BoundsERKNS_9TransformEPKfSC_
std::uint64_t make_room(GlassDrawContext& c) {
    const std::uint64_t per_quad = (c.array.indexed == 0) ? 4 : 6;
    std::uint64_t first = c.array.vertex_count;
    if (first + 4 > c.array.vertex_capacity ||
        (c.array.index_capacity != 0 && c.array.index_count + per_quad > c.array.index_capacity)) {
        c.array.dirty = static_cast<std::uint16_t>(c.array.dirty | ArrayState::kFlushed);
        c.array_flush();
        first = 0;
        c.array.index_cursor = c.array.index_storage;
        c.array.index_count = 0;
        c.array.index_capacity = ArrayState::kIndexCapacityAfterFlush;
    }
    c.array.vertex_count = first + 4;
    return first;
}

//@re D QuartzCore __ZN2CA3OGL9emit_quadERNS0_7ContextEPKdRKNS_6BoundsERKNS_9TransformEPKfSC_
void put_word(Vertex& v, std::uint64_t word) {
    std::memcpy(&v.tail[0], &word, sizeof word);
}

//@re D QuartzCore __ZN2CA3OGL9emit_quadERNS0_7ContextEPKdRKNS_6BoundsERKNS_9TransformEPKfSC_
void put_position(Vertex& v, float x, float y) {
    v.x = x;
    v.y = y;
    v.z = kZ;
    v.w = kW;
}

// The factor a clipped edge moves its coordinates by: (d0 - d1) / (double)(f0 - f1) narrowed (FSUB, FSUB, FCVT, FDIV,
// FCVT).
//@re D QuartzCore __ZN2CA3OGL9emit_quadERNS0_7ContextEPKdRKNS_6BoundsERKNS_9TransformEPKfSC_
float cut(double over, float span) {
    return static_cast<float>(over / static_cast<double>(span));
}

// The reciprocal of a projected point's w as the clip test takes it: 1 when |w - 1| is below 0.001 (qword_18e1169d0),
// infinity when w is not above 0, else 1 / w (0x18dd61454..0x18dd614fc).
//@re D QuartzCore __ZN2CA3OGL9emit_quadERNS0_7ContextEPKdRKNS_6BoundsERKNS_9TransformEPKfSC_
double inverse_w(double w) {
    const double near = std::bit_cast<double>(0x3F50624DD2F1A9FCull);
    double inverse = 1.0 / w;
    if (w <= 0.0) inverse = std::bit_cast<double>(0x7FF0000000000000ull);
    if (std::fabs(w + -1.0) < near) inverse = 1.0;
    return inverse;
}

// a < b ? a : b and a > b ? a : b as FCSEL with MI and GT pick them (the second when unordered).
//@re D QuartzCore __ZN2CA3OGL9emit_quadERNS0_7ContextEPKdRKNS_6BoundsERKNS_9TransformEPKfSC_
double less_of(double a, double b) {
    return (a < b) ? a : b;
}

//@re D QuartzCore __ZN2CA3OGL9emit_quadERNS0_7ContextEPKdRKNS_6BoundsERKNS_9TransformEPKfSC_
double greater_of(double a, double b) {
    return (a > b) ? a : b;
}

// A transform of no flags: the corners moved by the translation and narrowed, cut to the clip rectangle with their
// coordinates when the walk clips (0x18dd60f54..0x18dd610d8, 0x18dd61268..0x18dd61378, 0x18dd617e0..0x18dd618c0).
//@re D QuartzCore __ZN2CA3OGL9emit_quadERNS0_7ContextEPKdRKNS_6BoundsERKNS_9TransformEPKfSC_
void emit_translated(GlassDrawContext& c, const double* p, const Bounds& clip, const Transform& m, const float* s,
                     const float* t) {
    const double tx = m.m[12];
    const double ty = m.m[13];
    float x0 = static_cast<float>(tx + p[0]);
    float y0 = static_cast<float>(ty + p[1]);
    float x1 = static_cast<float>(p[2] + tx);
    float y1 = static_cast<float>(p[3] + ty);
    if (!(x1 > x0 && y1 > y0)) return;
    float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
    if (s != nullptr) {
        s0 = s[0];
        s1 = s[1];
        s2 = s[2];
        s3 = s[3];
    }
    float t0 = 0.0f, t1 = 0.0f, t2 = 0.0f, t3 = 0.0f;
    if (t != nullptr) {
        t0 = t[0];
        t1 = t[1];
        t2 = t[2];
        t3 = t[3];
    }
    if ((c.array.dirty & 0x40) != 0) {
        const double left = static_cast<double>(clip.x);
        const double top = static_cast<double>(clip.y);
        const double right = static_cast<double>(clip.w) + left;
        const double bottom = static_cast<double>(clip.h) + top;
        const double dx1 = static_cast<double>(x1);
        const double dx0 = static_cast<double>(x0);
        const double dy1 = static_cast<double>(y1);
        const double dy0 = static_cast<double>(y0);
        if (!(dx1 > left && right > dx0 && dy1 > top && bottom > dy0)) return;
        if (t == nullptr && s == nullptr) {
            if (dx0 < left) x0 = static_cast<float>(clip.x);
            if (right < dx1) x1 = static_cast<float>(right);
            if (dy0 < top) y0 = static_cast<float>(clip.y);
            if (bottom < dy1) y1 = static_cast<float>(bottom);
        } else {
            if (dx0 < left) {
                const float f = cut(left - dx0, x1 - x0);
                s0 = std::fma(s2 - s0, f, s0);
                if (t != nullptr) t0 = std::fma(t2 - t0, f, t0);
                x0 = static_cast<float>(clip.x);
            }
            if (right < dx1) {
                const float f = cut(dx1 - right, x1 - x0);
                s2 = std::fma(s0 - s2, f, s2);
                if (t != nullptr) t2 = std::fma(t0 - t2, f, t2);
                x1 = static_cast<float>(right);
            }
            if (dy0 < top) {
                const float f = cut(top - dy0, y1 - y0);
                s1 = std::fma(s3 - s1, f, s1);
                if (t != nullptr) t1 = std::fma(t3 - t1, f, t1);
                y0 = static_cast<float>(clip.y);
            }
            if (bottom < dy1) {
                const float f = cut(dy1 - bottom, y1 - y0);
                s3 = std::fma(s1 - s3, f, s3);
                if (t != nullptr) t3 = std::fma(t1 - t3, f, t3);
                y1 = static_cast<float>(bottom);
            }
        }
    }
    const std::uint64_t first = make_room(c);
    Vertex* v = c.array.vertices + static_cast<std::uint32_t>(first);
    c.array_indices(static_cast<unsigned>(first));
    const std::uint64_t word = c.draw_state.vertex_word;
    put_position(v[0], x0, y0);
    put_position(v[1], x1, y0);
    put_position(v[2], x1, y1);
    put_position(v[3], x0, y1);
    if (s != nullptr) {
        v[0].s0 = s0, v[0].t0 = s1;
        v[1].s0 = s2, v[1].t0 = s1;
        v[2].s0 = s2, v[2].t0 = s3;
        v[3].s0 = s0, v[3].t0 = s3;
    }
    if (t != nullptr) {
        v[0].s1 = t0, v[0].t1 = t1;
        v[1].s1 = t2, v[1].t1 = t1;
        v[2].s1 = t2, v[2].t1 = t3;
        v[3].s1 = t0, v[3].t1 = t3;
    }
    for (int i = 0; i < 4; ++i) put_word(v[i], word);
}

// One coordinate set of the flag path cut at an edge: `a[i] = fma(a[j] - a[i], f, a[i])` for the two pairs (FSUB and
// FMADD or FMLA per lane).
//@re D QuartzCore __ZN2CA3OGL9emit_quadERNS0_7ContextEPKdRKNS_6BoundsERKNS_9TransformEPKfSC_
void move_pair(float* a, int i, int j, int k, int l, float f) {
    const float di = a[j] - a[i];
    const float dk = a[l] - a[k];
    a[i] = std::fma(di, f, a[i]);
    a[k] = std::fma(dk, f, a[k]);
}

// A transform of flags alone: the corners scaled, turned and flipped by the flags, moved by the translation; the
// coordinates turned with them (simple_texcoords) and cut to the clip rectangle when the walk clips
// (0x18dd60d50..0x18dd60f50, 0x18dd6137c..0x18dd61450, 0x18dd61630..0x18dd617dc).
//@re D QuartzCore __ZN2CA3OGL9emit_quadERNS0_7ContextEPKdRKNS_6BoundsERKNS_9TransformEPKfSC_
void emit_flagged(GlassDrawContext& c, const double* p, const Bounds& clip, const Transform& m, const float* s,
                  const float* t) {
    const std::uint8_t flags = m.flags;
    double x0 = p[0], y0 = p[1], x1 = p[2], y1 = p[3];
    if (!(x1 > x0 && y1 > y0)) return;
    const double k = m.scale;
    if ((flags & Transform::kScale) != 0) {
        x0 = k * x0;
        y0 = k * y0;
        x1 = k * x1;
        y1 = k * y1;
    }
    // D4, D2 the first corner and D5, D0 the second after the quarter turn (x, y) -> (-y, x).
    double ax, ay, bx, by;
    if ((flags & Transform::kRotate90) != 0) {
        ax = -y0;
        ay = x0;
        bx = -y1;
        by = x1;
    } else {
        ax = x0;
        ay = y0;
        bx = x1;
        by = y1;
    }
    if ((flags & Transform::kFlipX) != 0) {
        ax = -ax;
        bx = -bx;
    }
    if ((flags & Transform::kFlipY) != 0) {
        ay = -ay;
        by = -by;
    }
    const double tx = m.m[12];
    const double ty = m.m[13];
    ax = ax + tx;
    ay = ay + ty;
    bx = bx + tx;
    by = by + ty;
    const double min_x = (bx < ax) ? bx : ax;
    const double max_x = (bx < ax) ? ax : bx;
    const double min_y = (by < ay) ? by : ay;
    const double max_y = (by < ay) ? ay : by;

    float ss[4], st[4], ts[4], tt[4];
    simple_texcoords(s, ss, st, flags);
    simple_texcoords(t, ts, tt, flags);

    double left = min_x, top = min_y, right = max_x, bottom = max_y;
    if ((c.array.dirty & 0x40) != 0) {
        const double cl = static_cast<double>(clip.x);
        const double ct = static_cast<double>(clip.y);
        const double cr = static_cast<double>(clip.w) + cl;
        const double cb = static_cast<double>(clip.h) + ct;
        if (!(max_x > cl && min_x < cr && max_y > ct && min_y < cb)) return;
        left = cl;
        if (min_x < cl) {
            const float f = static_cast<float>((cl - min_x) / (max_x - min_x));
            if (s != nullptr) {
                move_pair(ss, 0, 1, 3, 2, f);
                move_pair(st, 0, 1, 3, 2, f);
            }
            if (t != nullptr) {
                move_pair(ts, 0, 1, 3, 2, f);
                move_pair(tt, 0, 1, 3, 2, f);
            }
        } else {
            left = min_x;
        }
        right = cr;
        if (max_x > cr) {
            const float f = static_cast<float>((max_x - cr) / (max_x - left));
            if (s != nullptr) {
                move_pair(ss, 1, 0, 2, 3, f);
                move_pair(st, 1, 0, 2, 3, f);
            }
            if (t != nullptr) {
                move_pair(ts, 1, 0, 2, 3, f);
                move_pair(tt, 1, 0, 2, 3, f);
            }
        } else {
            right = max_x;
        }
        top = ct;
        if (min_y < ct) {
            const float f = static_cast<float>((ct - min_y) / (max_y - min_y));
            if (s != nullptr) {
                move_pair(ss, 0, 3, 1, 2, f);
                move_pair(st, 0, 3, 1, 2, f);
            }
            if (t != nullptr) {
                move_pair(ts, 0, 3, 1, 2, f);
                move_pair(tt, 0, 3, 1, 2, f);
            }
        } else {
            top = min_y;
        }
        bottom = cb;
        if (max_y > cb) {
            const float f = static_cast<float>((max_y - cb) / (max_y - top));
            if (s != nullptr) {
                move_pair(ss, 2, 1, 3, 0, f);
                move_pair(st, 2, 1, 3, 0, f);
            }
            if (t != nullptr) {
                move_pair(ts, 2, 1, 3, 0, f);
                move_pair(tt, 2, 1, 3, 0, f);
            }
        } else {
            bottom = max_y;
        }
    }
    const std::uint64_t first = make_room(c);
    Vertex* v = c.array.vertices + static_cast<std::uint32_t>(first);
    c.array_indices(static_cast<unsigned>(first));
    const std::uint64_t word = c.draw_state.vertex_word;
    const float fl = static_cast<float>(left);
    const float ft = static_cast<float>(top);
    const float fr = static_cast<float>(right);
    const float fb = static_cast<float>(bottom);
    put_position(v[0], fl, ft);
    put_position(v[1], fr, ft);
    put_position(v[2], fr, fb);
    put_position(v[3], fl, fb);
    if (s != nullptr) {
        for (int i = 0; i < 4; ++i) v[i].s0 = ss[i], v[i].t0 = st[i];
    }
    if (t != nullptr) {
        for (int i = 0; i < 4; ++i) v[i].s1 = ts[i], v[i].t1 = tt[i];
    }
    for (int i = 0; i < 4; ++i) put_word(v[i], word);
}

// A matrix transform: the four corners projected (apply_to_point4 in place); when the walk clips, a quad whose
// projection lies wholly outside the clip rectangle is dropped, nothing is cut (0x18dd610dc..0x18dd6126c,
// 0x18dd61454..0x18dd615ec, 0x18dd616dc..0x18dd616ec).
//@re D QuartzCore __ZN2CA3OGL9emit_quadERNS0_7ContextEPKdRKNS_6BoundsERKNS_9TransformEPKfSC_
void emit_projected(GlassDrawContext& c, const double* p, const Bounds& clip, const Transform& m, const float* s,
                    const float* t) {
    const double x0 = p[0], x1 = p[2];
    if (!(x1 > x0)) return;
    const double y0 = p[1], y1 = p[3];
    if (!(y1 > y0)) return;
    double q[4][4] = {{x0, y0, 0.0, 1.0}, {x1, y0, 0.0, 1.0}, {x0, y1, 0.0, 1.0}, {x1, y1, 0.0, 1.0}};
    apply_to_point4_in_place(m, &q[0][0], 4);
    if ((c.array.dirty & 0x40) != 0) {
        const double i0 = inverse_w(q[0][3]);
        const double i1 = inverse_w(q[1][3]);
        const double i2 = inverse_w(q[2][3]);
        const double i3 = inverse_w(q[3][3]);
        const double px0 = q[0][0] * i0, py0 = q[0][1] * i0;
        const double px1 = q[1][0] * i1, py1 = q[1][1] * i1;
        const double px2 = q[2][0] * i2, py2 = q[2][1] * i2;
        const double px3 = q[3][0] * i3, py3 = q[3][1] * i3;
        const double min_x = less_of(less_of(px0, px1), less_of(px2, px3));
        const double min_y23 = less_of(py2, py3);
        const double max_y23 = greater_of(py2, py3);
        const double min_y01 = less_of(py0, py1);
        const double max_y01 = greater_of(py0, py1);
        const double min_y = less_of(min_y01, min_y23);
        const double max_y = greater_of(max_y01, max_y23);
        const double cl = static_cast<double>(clip.x);
        if (min_x < cl) {
            const double max_x = greater_of(greater_of(px0, px1), greater_of(px2, px3));
            if (!(max_x > cl || std::isnan(max_x))) return;
        } else {
            const double cr = static_cast<double>(clip.w) + cl;
            if (cr <= min_x) return;
        }
        const double ct = static_cast<double>(clip.y);
        if (min_y < ct) {
            if (!(max_y > ct || std::isnan(max_y))) return;
        } else {
            const double cb = static_cast<double>(clip.h) + ct;
            if (!(cb > min_y || std::isnan(min_y))) return;
        }
    }
    const std::uint64_t first = make_room(c);
    Vertex* v = c.array.vertices + first;
    const int order[4] = {0, 1, 3, 2};
    for (int i = 0; i < 4; ++i) {
        const double* point = q[order[i]];
        v[i].x = static_cast<float>(point[0]);
        v[i].y = static_cast<float>(point[1]);
        v[i].z = static_cast<float>(point[2]);
        v[i].w = static_cast<float>(point[3]);
    }
    if (c.array.index_cursor != nullptr) c.array_indices(static_cast<unsigned>(first));
    Vertex* quad = c.array.vertices + (c.array.vertex_count - 4);
    if (s != nullptr) {
        quad[0].s0 = s[0], quad[0].t0 = s[1];
        quad[1].s0 = s[2], quad[1].t0 = s[1];
        quad[2].s0 = s[2], quad[2].t0 = s[3];
        quad[3].s0 = s[0], quad[3].t0 = s[3];
    }
    if (t != nullptr) {
        quad[0].s1 = t[0], quad[0].t1 = t[1];
        quad[1].s1 = t[2], quad[1].t1 = t[1];
        quad[2].s1 = t[2], quad[2].t1 = t[3];
        quad[3].s1 = t[0], quad[3].t1 = t[3];
    }
    const std::uint64_t word = c.draw_state.vertex_word;
    for (int i = 0; i < 4; ++i) put_word(quad[i], word);
}

} // namespace

//@re D QuartzCore __ZN2CA3OGL7Context13array_indicesEj
void GlassDrawContext::array_indices(unsigned first) {
    auto* out = static_cast<std::uint16_t*>(array.index_cursor) + array.index_count;
    const auto f = static_cast<std::uint16_t>(first);
    if (array.indexed == 1) {
        out[0] = f;
        out[1] = static_cast<std::uint16_t>(f + 1);
        out[2] = static_cast<std::uint16_t>(f + 2);
        out[3] = static_cast<std::uint16_t>(f + 2);
        out[4] = static_cast<std::uint16_t>(f + 3);
        out[5] = f;
        array.index_count += 6;
    } else if (array.indexed == 0) {
        out[0] = f;
        out[1] = static_cast<std::uint16_t>(f + 1);
        out[2] = static_cast<std::uint16_t>(f + 2);
        out[3] = static_cast<std::uint16_t>(f + 3);
        array.index_count += 4;
    }
}

//@re D QuartzCore __ZNK2CA3OGL7Context23need_transparent_sourceEv
bool need_transparent_source(const GlassDrawContext& c) {
    if ((c.gstate->flags & 0x400u) == 0) return false;
    if ((c.draw_state.fragment_shader & 0xFE) != 0x10) {
        const unsigned blend = c.draw_state.blend;
        if (blend > 0x19 || ((1u << blend) & 0x300C533u) == 0) return false;
    }
    const Surface* target = c.render_target;
    if (target == nullptr) return true;
    return (target->byte_9b & 0x60) == 0;
}

//@re D QuartzCore __ZN2CA3OGL16simple_texcoordsEPKfPfS3_RKNS_9TransformE
void simple_texcoords(const float* r, float* s, float* t, std::uint8_t flags) {
    if (r == nullptr) {
        for (int i = 0; i < 4; ++i) s[i] = t[i] = 0.0f;
        return;
    }
    s[0] = r[0];
    const float* third_t;
    const float* fourth_s;
    if ((flags & Transform::kRotate90) != 0) {
        t[0] = r[3];
        s[1] = r[0];
        t[1] = r[1];
        third_t = &r[1];
        fourth_s = &r[2];
    } else {
        t[0] = r[1];
        s[1] = r[2];
        t[1] = r[1];
        third_t = &r[3];
        fourth_s = &r[0];
    }
    s[2] = r[2];
    t[2] = *third_t;
    s[3] = *fourth_s;
    t[3] = r[3];
    if ((flags & Transform::kFlipX) != 0) {
        const float a[4] = {s[1], s[0], s[3], s[2]};
        const float b[4] = {t[1], t[0], t[3], t[2]};
        for (int i = 0; i < 4; ++i) s[i] = a[i], t[i] = b[i];
    }
    if ((flags & Transform::kFlipY) != 0) {
        const float a[4] = {s[3], s[2], s[1], s[0]};
        const float b[4] = {t[3], t[2], t[1], t[0]};
        for (int i = 0; i < 4; ++i) s[i] = a[i], t[i] = b[i];
    }
}

// The out-of-place form (the destination not the source, which copies z and w) is not reached from here and not ported.
//@re D QuartzCore __ZNK2CA9Transform15apply_to_point4EPdlPKdlm
void apply_to_point4_in_place(const Transform& transform, double* points, std::size_t count) {
    const double* m = transform.m;
    if ((transform.flags & Transform::kMatrix) != 0) {
        for (std::size_t i = 0; i < count; ++i) {
            double* p = points + 4 * i;
            const double x = p[0], y = p[1], z = p[2], w = p[3];
            double out[4];
            for (int lane = 0; lane < 4; ++lane) {
                double v = m[4 + lane] * y;
                v = std::fma(m[lane], x, v);
                v = std::fma(m[8 + lane], z, v);
                v = std::fma(m[12 + lane], w, v);
                out[lane] = v;
            }
            for (int lane = 0; lane < 4; ++lane) p[lane] = out[lane];
        }
        return;
    }
    for (std::size_t i = 0; i < count; ++i) {
        double* p = points + 4 * i;
        const double x = p[0], y = p[1];
        p[0] = std::fma(m[4], y, std::fma(m[0], x, m[12]));
        p[1] = std::fma(m[5], y, std::fma(m[1], x, m[13]));
    }
}

//@re D QuartzCore __ZN2CA3OGL9emit_quadERNS0_7ContextEPKdRKNS_6BoundsERKNS_9TransformEPKfSC_
void emit_quad(GlassDrawContext& c, const double* corners, const Bounds& clip, const Transform& transform,
               const float* s, const float* t) {
    if ((transform.flags & 0x1F) == 0) {
        emit_translated(c, corners, clip, transform, s, t);
    } else if ((transform.flags & Transform::kMatrix) != 0) {
        emit_projected(c, corners, clip, transform, s, t);
    } else {
        emit_flagged(c, corners, clip, transform, s, t);
    }
}

//@re D QuartzCore __ZN2CA3OGL18emit_quad_surroundERNS0_7ContextEPKNS_4Vec4IdEENS0_13ExtendedColorE
void emit_quad_surround(GlassDrawContext& c, const double (*points)[4], std::uint64_t colour) {
    struct Point {
        double x, y;
    };
    Point p[4];
    for (int i = 0; i < 4; ++i) {
        const double f = inverse_w(points[i][3]);
        p[i] = {points[i][0] * f, points[i][1] * f};
    }
    if ((p[2].y - p[1].y) * (p[1].x - p[0].x) < (p[1].y - p[0].y) * (p[2].x - p[1].x)) {
        std::swap(p[0], p[3]);
        std::swap(p[1], p[2]);
    }
    // The two points with the smallest y; the start is the one to the right of the other when they are apart in x.
    unsigned first = p[0].y >= p[1].y ? 1 : 0, second = first ^ 1u;
    for (unsigned i = 2; i < 4; ++i) {
        if (p[i].y < p[first].y) {
            second = first;
            first = i;
        } else if (p[i].y < p[second].y) {
            second = i;
        }
    }
    const double apart = std::fabs(p[first].x - p[second].x);
    if (p[first].x < p[second].x || apart < std::bit_cast<double>(0x3F50624DD2F1A9FCull)) second = first;
    const Point p0 = p[second], p1 = p[(second + 1) & 3], p2 = p[second ^ 2], p3 = p[(second + 3) & 3];
    Bounds clip;
    if (!get_clip_bounds(c, clip)) return;
    const double x0 = clip.x, y0 = clip.y, x1 = clip.x + clip.w, y1 = clip.y + clip.h;

    const std::uint8_t function = c.draw_state.fragment_shader;
    c.draw_state.fragment_shader = 0;
    ClippedArray quads;
    quads.context = &c;
    quads.clip = c.gstate->clip;
    quads.flags = 0x100;
    c.clipped_array_start(quads);
    const auto quad = [&](Point a, Point b, Point d, Point e) {
        const std::uint64_t at = c.array.vertex_count;
        c.array.vertex_count = at + 4;
        Vertex* v = c.array.vertices + at;
        const Point corners[4] = {a, b, d, e};
        for (int i = 0; i < 4; ++i) {
            put_position(v[i], static_cast<float>(corners[i].x), static_cast<float>(corners[i].y));
            put_word(v[i], colour);
        }
        if (c.array.index_cursor != nullptr) c.array_indices(static_cast<unsigned>(at));
    };
    Bounds rect;
    while (c.clipped_array_next_rect(quads, rect)) {
        const std::uint64_t indices = c.array.indexed != 0 ? 48 : 32;
        if (c.array.vertex_count + 32 > c.array.vertex_capacity ||
            (c.array.index_capacity != 0 && c.array.index_count + indices > c.array.index_capacity)) {
            c.array.dirty = static_cast<std::uint16_t>(c.array.dirty | ArrayState::kFlushed);
            c.array_flush();
            c.array.vertex_count = 0;
            c.array.index_cursor = c.array.index_storage;
            c.array.index_count = 0;
            c.array.index_capacity = ArrayState::kIndexCapacityAfterFlush;
        }
        if (p0.x > x0 && p0.y > y0) quad({x0, y0}, {p0.x, y0}, p0, {x0, p0.y});
        if (p0.y > y0 || p1.y > y0) {
            const double y = std::min({p0.y, y0, p1.y});
            quad({p0.x, y}, {p1.x, y}, p1, p0);
        }
        if (p1.x < x1 && p1.y > y0) quad({p1.x, y0}, {x1, y0}, {x1, p1.y}, p1);
        if (p1.x < x1 || p2.x < x1) {
            const double x = std::max({p1.x, x1, p2.x});
            quad(p1, {x, p1.y}, {x, p2.y}, p2);
        }
        if (p2.x < x1 && p2.y < y1) quad(p2, {x1, p2.y}, {x1, y1}, {p2.x, y1});
        if (p2.y < y1 || p3.y < y1) {
            const double y = std::max({p2.y, y1, p3.y});
            quad(p3, p2, {p2.x, y}, {p3.x, y});
        }
        if (p3.x > x0 && p3.y < y1) quad({x0, p3.y}, p3, {p3.x, y1}, {x0, y1});
        if (p0.x > x0 || p3.x > x0) {
            const double x = std::min({p0.x, x0, p3.x});
            quad({x, p0.y}, p0, p3, {x, p3.y});
        }
    }
    c.draw_state.fragment_shader = function;
}

//@re D QuartzCore __ZN2CA3OGL18emit_one_part_rectERNS0_7ContextERKNS0_9RectStateEPKfS7_j
void emit_one_part_rect(GlassDrawContext& c, const RectState& state, const float* s, const float* t, unsigned a5) {
    const Rect& r = *state.rect;
    const double w = r.w;
    const double h = r.h;
    const double shorter = (w < h) ? w : h;
    if (!(shorter > 0.0)) return;
    const double x0 = r.x;
    const double y0 = r.y;
    const double x1 = x0 + w;
    const double y1 = y0 + h;
    const double corners[4] = {x0, y0, x1, y1};
    const bool surround = ((a5 & 0xFFFF8000u) != 0) ? true : need_transparent_source(c);
    if (state.prepare == nullptr && state.finish == nullptr) {
        // The walk over the clip, flagged 0x100 (rewound per rectangle) and 1 when the transform has no matrix (the
        // quad is cut, not scissored).
        ClippedArray quads;
        quads.context = &c;
        quads.clip = c.gstate->clip;
        quads.flags = static_cast<std::uint16_t>(0x100u | (((state.transform->flags >> 4) & 1u) ^ 1u));
        c.clipped_array_start(quads);
        Bounds rect;
        while (c.clipped_array_next_rect(quads, rect)) emit_quad(c, corners, rect, *state.transform, s, t);
    } else {
        Vertex* v = c.array.vertices;
        double points[4][4] = {{x0, y0, 0.0, 1.0}, {x1, y0, 0.0, 1.0}, {x0, y1, 0.0, 1.0}, {x1, y1, 0.0, 1.0}};
        if (s != nullptr) {
            v[0].s0 = s[0], v[0].t0 = s[1];
            v[1].s0 = s[2], v[1].t0 = s[1];
            v[2].s0 = s[0], v[2].t0 = s[3];
            v[3].s0 = s[2], v[3].t0 = s[3];
        }
        if (t != nullptr) {
            v[0].s1 = t[0], v[0].t1 = t[1];
            v[1].s1 = t[2], v[1].t1 = t[1];
            v[2].s1 = t[0], v[2].t1 = t[3];
            v[3].s1 = t[2], v[3].t1 = t[3];
        }
        const std::uint64_t word = c.draw_state.vertex_word;
        for (int i = 0; i < 4; ++i) put_word(v[i], word);
        if (state.prepare != nullptr) state.prepare(state, &points[0][0], v, 4);
        const Transform& m = *state.transform;
        if ((m.flags & 0x1F) != 0) {
            apply_to_point4(m, v, &points[0][0], 4);
        } else {
            for (int i = 0; i < 4; ++i) {
                v[i].x = static_cast<float>(points[i][0] + m.m[12]);
                v[i].y = static_cast<float>(points[i][1] + m.m[13]);
                v[i].z = static_cast<float>(points[i][2] + 0.0);
                v[i].w = static_cast<float>(points[i][3] + 0.0);
            }
        }
        if (state.finish != nullptr) state.finish(state, v, 4);
        emit_quad_indices(c, state.clip, kOnePartIndices, 4, 4);
    }
    if (!surround) return;
    double ring[4][4] = {{x0, y0, 0.0, 1.0}, {x1, y0, 0.0, 1.0}, {x1, y1, 0.0, 1.0}, {x0, y1, 0.0, 1.0}};
    apply_to_point4_in_place(*state.transform, &ring[0][0], 4);
    emit_quad_surround(c, ring, a5 < 0x8000u ? 0 : c.draw_state.vertex_word);
}

} // namespace Glassier::Material::Filter
