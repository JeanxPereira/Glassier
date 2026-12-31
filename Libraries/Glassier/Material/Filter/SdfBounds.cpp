#include "Material/Filter/SdfBounds.h"

#include "Material/Filter/OnePartRect.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>

// 26A434's emit_sdf_bounds with the two rules 26B131 changed in emit_sdf_bounds_internal
// (Glassier-Evidence Notes/QuartzCore/EmitSdfBounds26B131.md): the 2x2 keeps the sign of its
// determinant, and the shadow test counts any shadow offset and the ring shadow's reach. Same arithmetic, same order,
// same float and double types as the reading.

namespace Glassier::Material::Filter {

// The tables as 26B131 holds them (re bytes QuartzCore 0x18e10d404 72, 0x18e10d44c 8, 0x18e10d454 200; the same on
// 26A434).
const std::uint16_t kNinePartIndices[36] = {
    0, 1, 5, 4, 3, 7, 6, 2, 10, 11, 15, 14, 9, 13, 12, 8,
    1, 2, 6, 5, 4, 5, 9, 8, 6, 7, 11, 10, 9, 10, 14, 13,
    5, 6, 10, 9,
};

const std::uint16_t kOnePartIndices[4] = {0, 1, 3, 2};

const std::uint16_t kNinePartWithShadowIndices[100] = {
    14, 15, 21, 20, 8, 9, 15, 14, 20, 21, 27, 26, 13, 14, 20, 19, 15, 16, 22, 21,
    7, 8, 14, 13, 9, 10, 16, 15, 21, 22, 28, 27, 19, 20, 26, 25,
    2, 3, 9, 8, 26, 27, 33, 32, 12, 13, 19, 18, 16, 17, 23, 22,
    0, 1, 7, 6, 1, 2, 8, 7, 6, 7, 13, 12, 4, 5, 11, 10,
    3, 4, 10, 9, 10, 11, 17, 16, 28, 29, 35, 34, 27, 28, 34, 33,
    22, 23, 29, 28, 24, 25, 31, 30, 25, 26, 32, 31, 18, 19, 25, 24,
};

namespace {

constexpr double kDoubleMax = std::numeric_limits<double>::max();

// The rectangle of doubles as the `Bounds` that covers it: the origin clamped from below and the far corner from above
// (FMAXNM / FMINNM with 0xC1BFFFFFFF000000 and 0x41C0000000000000), the origin rounded down (FCVTMS), the far corner up
// (FCVTPS), the size their difference (0x18dd9117c..0x18dd911b0).
//@re D QuartzCore __ZN2CA3OGL17emit_quad_indicesERNS0_7ContextERKNS0_9RectStateEPKtmmm
Bounds bounds_covering(const Rect& r) {
    const double lo = std::bit_cast<double>(0xC1BFFFFFFF000000ull);
    const double hi = std::bit_cast<double>(0x41C0000000000000ull);
    const double x0 = std::fmax(r.x, lo);
    const double y0 = std::fmax(r.y, lo);
    const double x1 = std::fmin(r.x + r.w, hi);
    const double y1 = std::fmin(r.y + r.h, hi);
    const auto fx = static_cast<std::int64_t>(std::floor(x0));
    const auto fy = static_cast<std::int64_t>(std::floor(y0));
    const auto cx = static_cast<std::int64_t>(std::ceil(x1));
    const auto cy = static_cast<std::int64_t>(std::ceil(y1));
    Bounds b;
    b.x = static_cast<std::int32_t>(fx);
    b.y = static_cast<std::int32_t>(fy);
    b.w = static_cast<std::int32_t>(cx - fx);
    b.h = static_cast<std::int32_t>(cy - fy);
    return b;
}

// A size with a zero or a NaN lane covers nothing (FCMEQ against 0, then against itself).
//@re D QuartzCore __ZN2CA3OGL17emit_quad_indicesERNS0_7ContextERKNS0_9RectStateEPKtmmm
bool covers_nothing(double w, double h) {
    return w == 0.0 || h == 0.0 || std::isnan(w) || std::isnan(h);
}

//@re D QuartzCore __ZNK2CA5Shape10intersectsERKNS_6BoundsE
std::int32_t wrap_add(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) + static_cast<std::uint32_t>(b));
}

//@re D QuartzCore __ZNK2CA5Shape10intersectsERKNS_6BoundsE
std::int32_t wrap_sub(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(a) - static_cast<std::uint32_t>(b));
}

//@re D QuartzCore __ZNK2CA5Shape10intersectsERKNS_6BoundsE
std::int32_t record_word(const Shape* shape, std::size_t offset) {
    std::int32_t v;
    std::memcpy(&v, reinterpret_cast<const unsigned char*>(shape) + offset, sizeof(v));
    return v;
}

// The union of two rectangles given as origin and size, over the non-empty one when the other is empty; `a` keeps the
// result. The min and max are the select forms the function uses (FMINNM / FMAXNM on the corners).
//@re D QuartzCore __ZN2CA3OGLL24emit_sdf_bounds_internalERNS0_7ContextEPKNS0_5LayerEfffNS_4Vec2IfEEPNS0_7SurfaceEffbfS7_
void unite(double& ax, double& ay, double& aw, double& ah, double bx, double by, double bw, double bh) {
    const bool a_empty = aw <= 0.0 || ah <= 0.0;
    const bool b_empty = bw <= 0.0 || bh <= 0.0;
    if (a_empty) {
        if (!b_empty) {
            ax = bx;
            ay = by;
            aw = bw;
            ah = bh;
        }
        return;
    }
    if (b_empty) {
        return;
    }
    const double max_x = ax + aw;
    const double max_y = ay + ah;
    const double b_max_x = bx + bw;
    const double b_max_y = by + bh;
    const double min_x = std::fmin(ax, bx);
    const double min_y = std::fmin(ay, by);
    const double far_x = std::fmax(max_x, b_max_x);
    const double far_y = std::fmax(max_y, b_max_y);
    ax = min_x;
    ay = min_y;
    aw = far_x - min_x;
    ah = far_y - min_y;
}

} // namespace

//@re D QuartzCore __ZNK2CA5Shape10intersectsERKNS_6BoundsE
bool shape_intersects(const Shape* shape, const Bounds& a2) {
    if (a2.w == 0 || a2.h == 0) {
        return false;
    }
    const std::uintptr_t tagged = reinterpret_cast<std::uintptr_t>(shape);
    std::int32_t ox;
    std::int32_t oy;
    std::int32_t sw;
    std::int32_t sh;
    if ((tagged & 1) != 0) {
        if (tagged == 1) {
            return false;
        }
        ox = static_cast<std::int32_t>(static_cast<std::int64_t>(tagged) >> 48);
        oy = static_cast<std::int32_t>(static_cast<std::int16_t>(static_cast<std::uint64_t>(tagged) >> 32));
        sw = static_cast<std::int32_t>(static_cast<std::uint32_t>(tagged) >> 17);
        sh = static_cast<std::int32_t>((static_cast<std::uint32_t>(tagged) >> 2) & 0x7FFF);
    } else {
        const std::int32_t kind = record_word(shape, 4);
        if (kind == 6) {
            return false;
        }
        if (kind != 12) {
            throw std::runtime_error(
                "NOT VERIFIED: CA::Shape::intersects(Shape const*) (a clip that is not a rectangle) is unread");
        }
        const std::int32_t y0 = record_word(shape, 0x14);
        const std::int32_t x0 = record_word(shape, 0x1C);
        const std::int32_t x1 = record_word(shape, 0x20);
        const std::int32_t y1 = record_word(shape, 0x24);
        ox = x0;
        oy = y0;
        sw = wrap_sub(x1, x0);
        sh = wrap_sub(y1, y0);
    }

    if (std::min(sw, a2.w) <= 0 || std::min(sh, a2.h) <= 0) {
        return false;
    }
    const std::int32_t far_x = std::min(wrap_add(ox, sw), wrap_add(a2.x, a2.w));
    const std::int32_t far_y = std::min(wrap_add(oy, sh), wrap_add(a2.y, a2.h));
    const std::int32_t dx = wrap_sub(far_x, std::max(ox, a2.x));
    const std::int32_t dy = wrap_sub(far_y, std::max(oy, a2.y));
    return !(dx <= 0 || dy <= 0);
}

//@own: the tagged word shape_intersects decodes, built for a context or a test that needs an inline rectangle clip
const Shape* shape_from_rect(int x, int y, int w, int h) {
    const std::uint64_t word = (static_cast<std::uint64_t>(static_cast<std::uint16_t>(x)) << 48) |
                               (static_cast<std::uint64_t>(static_cast<std::uint16_t>(y)) << 32) |
                               (static_cast<std::uint64_t>(w & 0x7FFF) << 17) |
                               (static_cast<std::uint64_t>(h & 0x7FFF) << 2) | 1u;
    return reinterpret_cast<const Shape*>(static_cast<std::uintptr_t>(word));
}

// Before each array_rect of its walk (0x18e00c97c).
//@re D QuartzCore __ZN2CA3OGL12emit_combineERNS0_7ContextENS0_15TextureFunctionEPNS0_7SurfaceEiS5_iPKNS_5ShapeERKNS_4Vec4IfEE
void GlassDrawContext::MakeRoom() {
    const std::size_t needed = array.indexed != 0 ? 6 : 4;
    if (array.vertex_count + 4 <= array.vertex_capacity && (array.index_capacity == 0 || array.index_count + needed <= array.index_capacity)) return;
    array.dirty = static_cast<std::uint16_t>(array.dirty | ArrayState::kFlushed);
    array_flush();
    array.vertex_count = 0;
    array.index_cursor = array.index_storage;
    array.index_count = 0;
    array.index_capacity = ArrayState::kIndexCapacityAfterFlush;
}

//@re D QuartzCore __ZN2CA3OGL7Context17array_indices_vecEPKt
void GlassDrawContext::array_indices_vec(const std::uint16_t* quad) {
    auto* out = static_cast<std::uint16_t*>(array.index_cursor) + array.index_count;
    if (array.indexed == 1) {
        out[0] = quad[0];
        out[1] = quad[1];
        out[2] = quad[2];
        out[3] = quad[2];
        out[4] = quad[3];
        out[5] = quad[0];
        array.index_count += 6;
    } else if (array.indexed == 0) {
        out[0] = quad[0];
        out[1] = quad[1];
        out[2] = quad[2];
        out[3] = quad[3];
        array.index_count += 4;
    }
}

// The flag form (no 0x10): (fma(m4, y, fma(m0, x, m12)), fma(m5, y, fma(m1, x, m13))) with z and w copied; the matrix
// form: each output lane i is fma(m[12+i], w, fma(m[8+i], z, fma(m[i], x, m[4+i] * y))). The in-place form (the
// destination the source) is not reached by the grid and not ported.
//@re D QuartzCore __ZNK2CA9Transform15apply_to_point4EPflPKdlm
void apply_to_point4(const Transform& t, Vertex* vertices, const double* points, std::size_t count) {
    const double* m = t.m;
    if ((t.flags & Transform::kMatrix) != 0) {
        for (std::size_t i = 0; i < count; ++i) {
            const double* p = points + 4 * i;
            float* out = &vertices[i].x;
            for (int lane = 0; lane < 4; ++lane) {
                double v = m[4 + lane] * p[1];
                v = std::fma(m[lane], p[0], v);
                v = std::fma(m[8 + lane], p[2], v);
                v = std::fma(m[12 + lane], p[3], v);
                out[lane] = static_cast<float>(v);
            }
        }
        return;
    }
    for (std::size_t i = 0; i < count; ++i) {
        const double* p = points + 4 * i;
        const double x = std::fma(m[4], p[1], std::fma(m[0], p[0], m[12]));
        const double y = std::fma(m[5], p[1], std::fma(m[1], p[0], m[13]));
        vertices[i].x = static_cast<float>(x);
        vertices[i].y = static_cast<float>(y);
        vertices[i].z = static_cast<float>(p[2]);
        vertices[i].w = static_cast<float>(p[3]);
    }
}

// The symbol names a Context and a RectState; the code takes the context's first vertex and a Transform (it reads the
// flag byte at +0x90 and the translation at +0x60), which is what the caller passes.
//@re D QuartzCore __ZN2CA3OGLL24generate_sdf_vertex_gridERNS0_7ContextERKNS0_9RectStateEiPKdS7_PKfS9_PKNS0_7SurfaceEf
void generate_sdf_vertex_grid(Vertex* a1, const Transform& a2, int a3, const double* a4, const double* a5,
                              const float* a6, const float* a7, const Surface* a8, float a9) {
    double points[36][4];
    for (int row = 0; row < a3; ++row) {
        for (int col = 0; col < a3; ++col) {
            const int index = col + row * a3;
            points[index][0] = a4[col];
            points[index][1] = a5[row];
            points[index][2] = 0.0;
            points[index][3] = 1.0;
            a1[index].s0 = a6[col];
            a1[index].t0 = a7[row];
        }
    }
    const std::size_t count = static_cast<std::size_t>(a3) * static_cast<std::size_t>(a3);
    if ((a2.flags & 0x1F) != 0) {
        apply_to_point4(a2, a1, &points[0][0], count);
    } else {
        for (std::size_t i = 0; i < count; ++i) {
            a1[i].x = static_cast<float>(points[i][0] + a2.m[12]);
            a1[i].y = static_cast<float>(points[i][1] + a2.m[13]);
            a1[i].z = static_cast<float>(points[i][2] + 0.0);
            a1[i].w = static_cast<float>(points[i][3] + 0.0);
        }
    }
    if (a8 != nullptr) {
        const float inverse_width = 1.0f / static_cast<float>(a8->width);
        const float inverse_height = 1.0f / static_cast<float>(a8->height);
        const float negated_origin_x = -static_cast<float>(a8->origin_x);
        const float negated_origin_y = -static_cast<float>(a8->origin_y);
        for (std::size_t i = 0; i < count; ++i) {
            // The position scaled and moved by the surface's origin in one fused step (FMLA).
            const float u = std::fma(a1[i].x, a9, negated_origin_x);
            const float v = std::fma(a1[i].y, a9, negated_origin_y);
            a1[i].s1 = u * inverse_width;
            a1[i].t1 = v * inverse_height;
        }
    }
}

// The symbol's second parameter names a RectState; the code reads a rectangle of doubles at its address, and every
// caller in the family passes null (the RectState's +0x28, zeroed and never written).
//@re D QuartzCore __ZN2CA3OGL17emit_quad_indicesERNS0_7ContextERKNS0_9RectStateEPKtmmm
void emit_quad_indices(GlassDrawContext& a1, const Rect* a2, const std::uint16_t* a3, std::uint64_t a4,
                       std::uint64_t a5) {
    Bounds clip_bounds;
    const Bounds* limit = nullptr;
    if (a2 != nullptr) {
        if (!covers_nothing(a2->w, a2->h)) {
            clip_bounds = bounds_covering(*a2);
        }
        limit = &clip_bounds;
    }

    const unsigned per_quad = (a1.array.indexed != 0) ? 6 : 4;
    ClippedArray quads;
    quads.context = &a1;
    quads.clip = a1.gstate->clip;
    quads.flags = 0x100;
    quads.limit = limit;
    a1.clipped_array_start(quads);
    Bounds rect;
    while (a1.clipped_array_next_rect(quads, rect)) {
        a1.array.vertex_count = a5;
        for (std::uint64_t i = 0; i < a4; i += 4) {
            if (static_cast<std::uint32_t>(per_quad + static_cast<std::uint32_t>(a1.array.index_count)) >
                static_cast<std::uint32_t>(a1.array.index_capacity)) {
                a1.array.dirty = static_cast<std::uint16_t>(a1.array.dirty | ArrayState::kFlushed);
                a1.array_flush();
                a1.array.index_cursor = a1.array.index_storage;
                a1.array.index_count = 0;
                a1.array.index_capacity = ArrayState::kIndexCapacityAfterFlush;
                a1.array.vertex_count = a5;
            }
            a1.array_indices_vec(&a3[i]);
        }
    }
}

//@re D QuartzCore __ZN2CA3OGLL24emit_sdf_bounds_internalERNS0_7ContextEPKNS0_5LayerEfffNS_4Vec2IfEEPNS0_7SurfaceEffbfS7_
void emit_sdf_bounds_internal(GlassDrawContext& a1, const Layer* a2, Surface* a3, bool a4, float a5, float a6,
                              float a7, float a8, float a9, float a10, float a11, float a12, Float2 a17) {
    // The element's rectangle and the radii of its four corners.
    Rect element;
    float radius_0;
    float radius_1;
    float radius_2;
    float radius_3;
    if ((a2->flags & Layer::kMergedSdf) != 0) {
        element = a2->merged_rect;
        radius_0 = a2->merged_radii[0];
        radius_1 = a2->merged_radii[1];
        radius_2 = a2->merged_radii[2];
        radius_3 = a2->merged_radii[3];
    } else {
        if ((a2->flags & Layer::kNoSdf) != 0) {
            return;
        }
        element = a2->bounds;
        const LayerExtension* ext = a2->extension;
        if (ext == nullptr) {
            radius_0 = radius_1 = radius_2 = radius_3 = 0.0f;
        } else if (ext->corner_radii != nullptr) {
            radius_0 = static_cast<float>(ext->corner_radii[0]);
            radius_1 = static_cast<float>(ext->corner_radii[1]);
            radius_2 = static_cast<float>(ext->corner_radii[2]);
            radius_3 = static_cast<float>(ext->corner_radii[3]);
        } else {
            const float uniform = ext->corner_radius;
            if (uniform != uniform) {
                if (std::bit_cast<std::uint32_t>(uniform) == 0x7FE00000u) {
                    // The capsule: half of the shorter side.
                    const double shorter = (element.w < element.h) ? element.w : element.h;
                    radius_0 = radius_1 = radius_2 = radius_3 = static_cast<float>(shorter * 0.5);
                } else {
                    radius_0 = radius_1 = radius_2 = radius_3 = 0.0f;
                }
            } else {
                radius_0 = radius_1 = radius_2 = radius_3 = uniform;
            }
        }
    }

    const double* matrix = a2->matrix;
    const std::uint32_t corner_curve = a2->corner_curve;

    // The layer's own 2x2. 26B131: `scale` is the reciprocal of the larger column norm times |determinant|, and the
    // gradient's 2x2 takes that reciprocal with the determinant's sign (0x18dfc9208..0x18dfc9240); 26A434 had the
    // signed determinant in `scale` and the reciprocal alone in the 2x2.
    float scale;
    float tr_x;
    float tr_y;
    float tr_z;
    float tr_w;
    if (matrix != nullptr) {
        const float m0 = static_cast<float>(matrix[0]);
        const float m1 = static_cast<float>(matrix[1]);
        const float m4 = static_cast<float>(matrix[4]);
        const float m5 = static_cast<float>(matrix[5]);
        const float cross = m4 * m1;
        const float determinant = std::fma(m5, m0, -cross);
        const float column_1 = std::sqrt(std::fma(m5, m5, m1 * m1));
        const float column_0 = std::sqrt(std::fma(m4, m4, m0 * m0));
        const float inverse_norm = 1.0f / std::fmax(column_1, column_0);
        scale = inverse_norm * std::fabs(determinant);
        const float signed_norm = (determinant < 0.0f) ? -inverse_norm : inverse_norm;
        tr_w = signed_norm * m0;
        tr_x = signed_norm * m5;
        tr_y = -(m1 * signed_norm);
        tr_z = -(m4 * signed_norm);
    } else {
        scale = 1.0f;
        tr_w = 1.0f;
        tr_x = 1.0f;
        tr_y = 0.0f;
        tr_z = 0.0f;
    }

    // The element's rectangle, the shadow's and the ring shadow's, each as an origin and a size: the element's moved
    // out by a6 and the others grown to their reach.
    const double origin_x = element.x;
    const double origin_y = element.y;
    const double width = element.w;
    const double height = element.h;

    double shadow_x = origin_x + static_cast<double>(a8);
    double shadow_y = origin_y + static_cast<double>(a9);
    double main_x = origin_x;
    double main_y = origin_y;
    double main_w = width;
    double main_h = height;
    double shadow_w;
    double shadow_h;
    const double widest = (width > height) ? width : height;
    const double narrowest = (width < height) ? width : height;
    if (widest < kDoubleMax) {
        if (narrowest > 0.0) {
            const double inset = static_cast<double>(-a6 / scale);
            main_x = origin_x + inset;
            main_y = origin_y + inset;
            const double twice = inset * -2.0;
            main_w = twice + width;
            main_h = twice + height;
            if (main_w <= 0.0 || main_h <= 0.0) {
                main_w = 0.0;
                main_h = 0.0;
            }
        }
        if (narrowest > 0.0) {
            const double grow = static_cast<double>(-a7 / scale);
            shadow_x += grow;
            shadow_y += grow;
            const double twice = grow * -2.0;
            const double w = twice + width;
            const double h = twice + height;
            const bool keep = !(0.0 >= std::fmin(w, h));
            shadow_w = keep ? w : 0.0;
            shadow_h = keep ? h : 0.0;
        } else {
            shadow_w = width;
            shadow_h = height;
        }
    } else {
        shadow_w = width;
        shadow_h = height;
    }

    Gstate* const gstate = a1.gstate;

    // The union of the element and the shadow, over the ones that are not empty.
    Rect bounds_rect {main_x, main_y, main_w, main_h};
    unite(bounds_rect.x, bounds_rect.y, bounds_rect.w, bounds_rect.h, shadow_x, shadow_y, shadow_w, shadow_h);

    // What the draw covers of the shadow (the shadow and the ring shadow), kept for the quads.
    double covered_shadow_x = shadow_x;
    double covered_shadow_y = shadow_y;
    double covered_shadow_w = shadow_w;
    double covered_shadow_h = shadow_h;
    const double stored_main_x = main_x;
    const double stored_main_y = main_y;
    if (a12 > 0.0f) {
        double ring_x = origin_x + static_cast<double>(a17.x);
        double ring_y = origin_y + static_cast<double>(a17.y);
        double ring_w = width;
        double ring_h = height;
        if (widest < kDoubleMax) {
            if (narrowest > 0.0) {
                const double grow = static_cast<double>(-a12 / scale);
                ring_x += grow;
                ring_y += grow;
                const double twice = grow * -2.0;
                const double w = twice + width;
                const double h = twice + height;
                const bool keep = !(0.0 >= std::fmin(w, h));
                ring_w = keep ? w : 0.0;
                ring_h = keep ? h : 0.0;
            }
        }
        unite(covered_shadow_x, covered_shadow_y, covered_shadow_w, covered_shadow_h, ring_x, ring_y, ring_w, ring_h);
        unite(bounds_rect.x, bounds_rect.y, bounds_rect.w, bounds_rect.h, ring_x, ring_y, ring_w, ring_h);
    }

    bounds_rect.apply_transform(*gstate->transform);
    Bounds device_bounds;
    if (!covers_nothing(bounds_rect.w, bounds_rect.h)) {
        device_bounds = bounds_covering(bounds_rect);
    }
    if (!shape_intersects(gstate->clip, device_bounds)) {
        return;
    }

    // The rectangle every quad is built from, drawn under the current transform.
    const Rect main_rect {stored_main_x, stored_main_y, main_w, main_h};
    const Transform& transform = *gstate->transform;
    const double scale_d = static_cast<double>(scale);
    const float size_x = static_cast<float>(main_w * scale_d);
    const float size_y = static_cast<float>(main_h * scale_d);
    const float half_x = size_x * 0.5f;
    const float half_y = size_y * 0.5f;
    const float inset_x = half_x - a6;
    const float inset_y = half_y - a6;

    // The corner radii, from below at 0.01 (0x18e1189ec), scaled; whether they differ picks the mode.
    const float floor_radius = 0.01f;
    const float c0 = (radius_0 < floor_radius) ? floor_radius : radius_0;
    const float c1 = (radius_1 < floor_radius) ? floor_radius : radius_1;
    const float c2 = (radius_2 < floor_radius) ? floor_radius : radius_2;
    const float c3 = (radius_3 < floor_radius) ? floor_radius : radius_3;
    const bool differ = (c0 != c1) || (c1 != c2) || (c2 != c3);
    const bool continuous = (corner_curve & 3) != 0;
    const float scaled_0 = scale * c0;
    float blend_x = 0.0f;
    float blend_y = 0.0f;
    float arg2_z;
    float arg2_w;
    float mode;
    double reach;
    if (differ) {
        const float scaled_1 = scale * c1;
        const float scaled_2 = scale * c2;
        const float scaled_3 = scale * c3;
        float largest = (scaled_0 > scaled_1) ? scaled_0 : scaled_1;
        const float largest_23 = (scaled_2 > scaled_3) ? scaled_2 : scaled_3;
        largest = (largest > largest_23) ? largest : largest_23;
        reach = static_cast<double>(largest);
        blend_x = scaled_0;
        blend_y = scaled_1;
        arg2_z = scaled_2;
        arg2_w = scaled_3;
        mode = 5.0f;
        if (continuous) {
            blend_x = -blend_x;
            blend_y = -blend_y;
            arg2_z = -scaled_2;
            arg2_w = -scaled_3;
            reach = reach * 1.528665;
        }
    } else {
        reach = static_cast<double>(scaled_0);
        arg2_z = scaled_0;
        arg2_w = 0.0f;
        mode = 4.0f;
        if (!continuous) {
            blend_x = 1.0f;
            blend_y = 1.0f;
        } else {
            reach = reach * 1.528665;
            const auto blend = [&](float inset) {
                double t = static_cast<double>(inset + inset) * std::bit_cast<double>(0xBFF721E8A7A4B61Bull);
                t = t / reach;
                t = t + std::bit_cast<double>(0x400721E8A7A4B61Bull);
                if (t > 1.0) {
                    t = 1.0;
                }
                if (t < 0.0) {
                    t = 0.0;
                }
                return static_cast<float>(t);
            };
            blend_x = blend(inset_x);
            blend_y = blend(inset_y);
        }
    }

    const double reach_and_inset = reach + static_cast<double>(a6);
    a1.draw_state.state_60[0] = 1.0f;
    a1.draw_state.state_60[1] = 1.0f;
    a1.draw_state.state_60[2] = 0.0f;
    a1.draw_state.state_60[3] = 0.0f;
    // 26B131 (0x18dfc96f4..0x18dfc970c): any shadow offset, or a shadow or ring shadow reach above 0; 26A434 asked
    // fmaxnm(fmaxnm(a7, a8), a9) > 0.
    const bool has_shadow = (a8 != 0.0f) || (a9 != 0.0f) || (std::fmax(a7, a12) > 0.0f);
    const float corner_x = size_x * -0.5f;
    const float corner_y = size_y * -0.5f;

    SdfFragmentUniforms uniforms;
    uniforms.arg = Float4 {inset_x, inset_y, mode, a11};
    uniforms.tr = Float4 {tr_x, tr_y, tr_z, tr_w};
    uniforms.arg2 = Float4 {blend_x, blend_y, arg2_z, arg2_w};
    if (a4) {
        a1.draw_state.vertex_shader = differ ? kVertexShaderSdfCorners : kVertexShaderSdf;
        a1.draw_state.sdf_uniforms = uniforms;
    } else {
        a1.sdf_fragment_uniforms = uniforms;
    }

    const double main_far_x = main_rect.w + main_rect.x;
    const double main_far_y = main_rect.h + main_rect.y;
    const auto set_arg = [&](float z) { a1.sdf_fragment_uniforms.arg = Float4 {inset_x, inset_y, z, a11}; };
    const auto leave = [&]() {
        if (a4) {
            a1.draw_state.vertex_shader = 0;
        }
    };

    const float widest_half = (half_x > half_y) ? half_x : half_y;
    if (!(reach_and_inset >= static_cast<double>(widest_half))) {
        // The corners are too large for one quad: nine parts around the element.
        const float saved_mode = mode;
        const float limited_x =
            (reach_and_inset < static_cast<double>(half_x)) ? static_cast<float>(reach_and_inset) : half_x;
        const float limited_y =
            (reach_and_inset < static_cast<double>(half_y)) ? static_cast<float>(reach_and_inset) : half_y;
        const float grid_x = limited_x / scale;
        const float grid_y = limited_y / scale;
        if (has_shadow) {
            const double min_x = (covered_shadow_x > stored_main_x) ? stored_main_x : covered_shadow_x;
            const float min_x_f = static_cast<float>(min_x);
            const double min_y = (stored_main_y < covered_shadow_y) ? stored_main_y : covered_shadow_y;
            const float min_y_f = static_cast<float>(min_y);
            const double shadow_far_x = covered_shadow_w + covered_shadow_x;
            const double shadow_far_y = covered_shadow_h + covered_shadow_y;
            const double far_x = (shadow_far_x > main_far_x) ? shadow_far_x : main_far_x;
            const double far_y = (shadow_far_y > main_far_y) ? shadow_far_y : main_far_y;
            const float far_x_f = static_cast<float>(far_x);
            const float far_y_f = static_cast<float>(far_y);

            const double xs[6] = {static_cast<double>(min_x_f), stored_main_x, stored_main_x + static_cast<double>(grid_x),
                                  main_far_x - static_cast<double>(grid_x), main_far_x, static_cast<double>(far_x_f)};
            const double ys[6] = {static_cast<double>(min_y_f), stored_main_y, stored_main_y + static_cast<double>(grid_y),
                                  main_far_y - static_cast<double>(grid_y), main_far_y, static_cast<double>(far_y_f)};
            const float s[6] = {
                static_cast<float>(std::fma(xs[0] - stored_main_x, scale_d, static_cast<double>(corner_x))),
                corner_x,
                corner_x + limited_x,
                half_x - limited_x,
                half_x,
                static_cast<float>(std::fma(xs[5] - main_far_x, scale_d, static_cast<double>(half_x))),
            };
            const float t[6] = {
                static_cast<float>(std::fma(ys[0] - stored_main_y, scale_d, static_cast<double>(corner_y))),
                corner_y,
                corner_y + limited_y,
                half_y - limited_y,
                half_y,
                static_cast<float>(std::fma(ys[5] - main_far_y, scale_d, static_cast<double>(half_y))),
            };
            generate_sdf_vertex_grid(a1.array.vertices, transform, 6, xs, ys, s, t, a3, a10);
            emit_quad_indices(a1, nullptr, kNinePartWithShadowIndices + 20, 0x10, 0x24);
            set_arg(-saved_mode);
            emit_quad_indices(a1, nullptr, kNinePartWithShadowIndices + 36, 0x40, 0x24);
            set_arg(saved_mode + -4.0f);
            emit_quad_indices(a1, nullptr, kNinePartWithShadowIndices, 0x14, 0x24);
            leave();
        } else {
            const double xs[4] = {stored_main_x, stored_main_x + static_cast<double>(grid_x),
                                  main_far_x - static_cast<double>(grid_x), main_far_x};
            const double ys[4] = {stored_main_y, stored_main_y + static_cast<double>(grid_y),
                                  main_far_y - static_cast<double>(grid_y), main_far_y};
            const float s[4] = {corner_x, corner_x + limited_x, half_x - limited_x, half_x};
            const float t[4] = {corner_y, corner_y + limited_y, half_y - limited_y, half_y};
            generate_sdf_vertex_grid(a1.array.vertices, transform, 4, xs, ys, s, t, a3, a10);
            emit_quad_indices(a1, nullptr, kNinePartIndices, 0x10, 0x10);
            if (a4) {
                a1.draw_state.vertex_shader = kVertexShaderSdfNinePart;
                SdfFragmentUniforms record = uniforms;
                record.arg.z = saved_mode;
                a1.draw_state.sdf_uniforms = record;
            } else {
                set_arg(0.0f);
            }
            const std::uint64_t count = (reach >= static_cast<double>(a5)) ? 16 : 20;
            emit_quad_indices(a1, nullptr, kNinePartIndices + 16, count, 0x10);
            leave();
        }
    } else if (a3 == nullptr) {
        // No surface (the analytic highlight): the element's rectangle under the current transform as one quad, the
        // field's coordinates its corners (corner_x, corner_y, half_x, half_y), the rect state's other words zero
        // (0x18dfc9568..0x18dfc957c, 0x18dfc9714..0x18dfc9718, 0x18dfc9bf4..0x18dfc9c08).
        RectState state;
        state.rect = &main_rect;
        state.transform = &transform;
        const float field[4] = {corner_x, corner_y, half_x, half_y};
        emit_one_part_rect(a1, state, field, nullptr, 0);
        leave();
    } else if (!has_shadow) {
        const double xs[2] = {stored_main_x, main_rect.w + stored_main_x};
        const double ys[2] = {stored_main_y, main_rect.h + stored_main_y};
        const float s[2] = {corner_x, half_x};
        const float t[2] = {corner_y, half_y};
        generate_sdf_vertex_grid(a1.array.vertices, transform, 2, xs, ys, s, t, a3, a10);
        emit_quad_indices(a1, nullptr, kOnePartIndices, 4, 4);
        leave();
    } else {
        const double min_x = (covered_shadow_x > stored_main_x) ? stored_main_x : covered_shadow_x;
        const float min_x_f = static_cast<float>(min_x);
        const double min_y = (stored_main_y < covered_shadow_y) ? stored_main_y : covered_shadow_y;
        const float min_y_f = static_cast<float>(min_y);
        const double shadow_far_x = covered_shadow_x + covered_shadow_w;
        const double shadow_far_y = covered_shadow_y + covered_shadow_h;
        const double far_x = (shadow_far_x > main_far_x) ? shadow_far_x : main_far_x;
        const double far_y = (shadow_far_y > main_far_y) ? shadow_far_y : main_far_y;
        const float far_x_f = static_cast<float>(far_x);
        const float far_y_f = static_cast<float>(far_y);

        const double xs[4] = {static_cast<double>(min_x_f), stored_main_x, main_far_x, static_cast<double>(far_x_f)};
        const double ys[4] = {static_cast<double>(min_y_f), stored_main_y, main_far_y, static_cast<double>(far_y_f)};
        const float s[4] = {
            static_cast<float>(std::fma(xs[0] - stored_main_x, scale_d, static_cast<double>(corner_x))),
            corner_x,
            half_x,
            static_cast<float>(std::fma(xs[3] - main_far_x, scale_d, static_cast<double>(half_x))),
        };
        const float t[4] = {
            static_cast<float>(std::fma(ys[0] - stored_main_y, scale_d, static_cast<double>(corner_y))),
            corner_y,
            half_y,
            static_cast<float>(std::fma(ys[3] - main_far_y, scale_d, static_cast<double>(half_y))),
        };
        generate_sdf_vertex_grid(a1.array.vertices, transform, 4, xs, ys, s, t, a3, a10);
        emit_quad_indices(a1, nullptr, kNinePartIndices + 32, 4, 0x10);
        set_arg(-mode);
        emit_quad_indices(a1, nullptr, kNinePartIndices, 0x20, 0x10);
        leave();
    }
}

//@re D QuartzCore __ZN2CA3OGL15emit_sdf_boundsERNS0_7ContextEPKNS0_5LayerEffPNS0_7SurfaceEffNS_4Vec2IfEEbfS9_
void emit_sdf_bounds(GlassDrawContext& a1, const Layer* a2, Surface* a3, bool a4, float a5, float a6, float a7,
                     float a8, float a9, float a10, float a11, float a12) {
    // The state it draws under: the current one's words +0x08..+0x50 with the layer's own transform (Layer+0xE8) and +0x50
    // masked with 0x5FF.
    const Gstate* current = a1.gstate;
    Gstate pushed;
    pushed.clip = current->clip;
    pushed.transform = &a2->transform;
    pushed.blend_record = current->blend_record;
    pushed.flags = current->flags & 0x5FFu;
    pushed.parent = a1.set_gstate(&pushed);

    float limit_y = 4096.0f;
    if (!(a2->padding_y > 4096.0f)) {
        limit_y = a2->padding_y;
    }
    float limit_x = a2->padding_x;
    if (a5 < limit_x) {
        limit_x = a5;
    }
    const float ovalization = a2->extension->gradient_ovalization;
    emit_sdf_bounds_internal(a1, a2, a3, a4, limit_y, limit_x, a7, a8, a9, a6, ovalization, a10, Float2 {a11, a12});
    a1.set_gstate(a1.gstate->parent);
}

} // namespace Glassier::Material::Filter
