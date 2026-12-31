#pragma once

// QuartzCore's `CA::OGL::emit_one_part_rect` and what it calls, as 26B131 has them (Glassier-Evidence
// Notes/QuartzCore/OnePartRect26B131.md): the one quad of a rectangle, walked over the clip and cut to each of its
// rectangles (emit_quad), or written once through the rect state's callbacks. emit_sdf_bounds_internal draws a field
// whose corners cover the whole element through it when it has no source surface (the analytic highlight's path).

#include <Glassier/Material/GlassDrawContext.h>

#include <cstddef>
#include <cstdint>

namespace Glassier::Material::Filter {

// CA::OGL::RectState as emit_one_part_rect reads it. emit_sdf_bounds_internal builds one on its stack with the element's
// rectangle, the gstate's transform and every other word zero (0x18dfc9568..0x18dfc957c).
struct RectState {
    const Rect* rect = nullptr;              // +0x00: the rectangle (origin and size, doubles)
    const Transform* transform = nullptr;    // +0x08
    // +0x10: bits 1 and 8 an x / y edge off the pixel grid (rect_filter_bits), 0x1000 an opaque colour, 0x8000 the
    // surround in the colour, 0x20000 snap outward, 0x40000 passed to the binders (NinePartRect26B131.md §The rect state).
    std::uint32_t bits = 0;
    std::uint8_t edge_mask = 0;              // +0x14: 1 the min-x edge, 2 max-x, 4 min-y, 8 max-y
    // +0x18: called with the four points (x, y, 0, 1 as doubles) and the four vertices before they are transformed.
    void (*prepare)(const RectState& state, double* points, Vertex* vertices, int count) = nullptr;
    // +0x20: called with the four vertices after they are transformed.
    void (*finish)(const RectState& state, Vertex* vertices, int count) = nullptr;
    const Rect* clip = nullptr;              // +0x28: the rectangle emit_quad_indices' walk stays inside, or none
};

// CA::OGL::Context::need_transparent_source: whether the draw leaves what lies outside its quad to be cleared. False
// unless the gstate's flags have 0x400; then true when the fragment function is 0x10 or 0x11 or the blend byte is one of
// 0, 1, 4, 5, 8, 10, 14, 15, 24, 25 (0x300C533), and the render target is none or its +0x9B has neither 0x20 nor 0x40.
bool need_transparent_source(const GlassDrawContext& context);

// CA::OGL::simple_texcoords: the four corners' coordinates of the rectangle `rect` (x0, y0, x1, y1) as the flag
// transform `flags` turns it, s into `s` and t into `t` (vertex order (x0, y0), (x1, y0), (x1, y1), (x0, y1) before the
// turn); with no rectangle both are zero.
void simple_texcoords(const float* rect, float* s, float* t, std::uint8_t flags);

// CA::Transform::apply_to_point4(double*, long, double const*, long, unsigned long) in place (the destination the
// source), as emit_quad and emit_one_part_rect call it: `count` points of four doubles through the transform; the flag
// form maps x and y and keeps z and w.
void apply_to_point4_in_place(const Transform& transform, double* points, std::size_t count);

// CA::OGL::emit_quad: appends the quad of `corners` (x0, y0, x1, y1) under `transform` to the context's array, with the
// coordinates `s` and `t` (each x0, y0, x1, y1, or none) at the vertices' +0x10 and +0x18; when the clipped-array walk
// clips (the array's flag 0x40) a quad of no matrix is cut to `clip` with its coordinates, and any quad wholly outside
// it is dropped. A quad of no area is dropped.
void emit_quad(GlassDrawContext& context, const double* corners, const Bounds& clip, const Transform& transform,
               const float* s, const float* t);

// CA::OGL::Context::get_clip_bounds: the clip's bounds inside the render target's; false when they are empty.
bool get_clip_bounds(const GlassDrawContext& context, Bounds& bounds);

// CA::OGL::emit_quad_surround: up to eight quads in `colour` over what the clip's bounds hold outside the convex quad of
// `points` (x, y, z, w, in ring order), with texture function 0 (NinePartRect26B131.md).
void emit_quad_surround(GlassDrawContext& context, const double (*points)[4], std::uint64_t colour);

// CA::OGL::emit_one_part_rect: the rect state's rectangle as one quad with the coordinates `s` and `t` (each x0, y0,
// x1, y1, or none). Without callbacks the quad goes through emit_quad for each rectangle of the clip; with them it is
// written once at the start of the array and indexed by emit_quad_indices. `a5` at 0x8000 or above, or a draw that
// needs a transparent source, then draws the surround (emit_quad_surround): in the draw's colour from 0x8000, else 0.
void emit_one_part_rect(GlassDrawContext& context, const RectState& state, const float* s, const float* t,
                        unsigned a5);

} // namespace Glassier::Material::Filter
