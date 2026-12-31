#pragma once

// QuartzCore's `CA::OGL::emit_sdf_bounds` and what it calls, as 26B131 has them (Glassier-Evidence
// Notes/QuartzCore/EmitSdfBounds26B131.md): the quads a signed-distance-field kernel runs over, for a layer, its drop
// shadow and its ring shadow. The vertices are written from the first vertex of the context's array, the indices go
// through array_indices_vec once for each rectangle of the clip, and the field's uniforms go to
// `sdf_fragment_uniforms` (or, asked for a vertex shader, to the draw record).

#include <Glassier/Material/GlassDrawContext.h>

#include <cstddef>
#include <cstdint>

namespace Glassier::Material::Filter {

// CA::Shape::intersects(Bounds const&): whether the clip meets `bounds`. An inline rectangle and the empty and
// rectangle records (kinds 6 and 12) are read; a record of any other kind is CA::Shape::intersects(Shape const*),
// unread, and throws.
bool shape_intersects(const Shape* shape, const Bounds& bounds);

// The tagged word of the inline rectangle shape_intersects decodes: x and y in the signed 16 bits, w and h below 32768.
const Shape* shape_from_rect(int x, int y, int w, int h);

// CA::Transform::apply_to_point4(float*, long, double const*, long, unsigned long), as the grid calls it: `count`
// points of four doubles (x, y, z, w) through the transform into the first four floats of each vertex.
void apply_to_point4(const Transform& transform, Vertex* vertices, const double* points, std::size_t count);

// CA::OGL::generate_sdf_vertex_grid: the n x n grid from `vertices` on; vertex (row, col) is the point (xs[col],
// ys[row], 0, 1) through the transform, with (s[col], t[row]) as its field coordinates and, with a surface, the
// source's normalized coordinates (position * scale - origin) / size.
void generate_sdf_vertex_grid(Vertex* vertices, const Transform& transform, int n, const double* xs, const double* ys,
                              const float* s, const float* t, const Surface* surface, float scale);

// CA::OGL::emit_quad_indices: for each rectangle of the clip walk, `count` indices of `indices` four at a time through
// array_indices_vec, the array holding `vertex_count` vertices; a quad that does not fit flushes first. `clip` is a
// rectangle the walk stays inside, or null.
void emit_quad_indices(GlassDrawContext& context, const Rect* clip, const std::uint16_t* indices, std::uint64_t count,
                       std::uint64_t vertex_count);

// CA::OGL::emit_sdf_bounds_internal, its floats in the registers they arrive in: a5 the reach the nine-part form
// compares with, a6 the element's inset, a7 the shadow's reach, (a8, a9) the shadow's offset, a10 the source's scale,
// a11 the gradient ovalization, a12 the ring shadow's reach, a17 its offset.
void emit_sdf_bounds_internal(GlassDrawContext& context, const Layer* layer, Surface* surface, bool a4, float a5,
                              float a6, float a7, float a8, float a9, float a10, float a11, float a12, Float2 a17);

// CA::OGL::emit_sdf_bounds: draws `layer`'s field bounds under its own transform, with the kernel the caller selected.
// The eight floats are s0..s7; from the background filter: a5 = -(largest scale * key-fill effect offset), a6 = the x
// scale, a7 = twice the shadow radius, (a8, a9) = the negated shadow offset, a10 = the ring shadow's expansion,
// (a11, a12) = the negated ring shadow offset.
void emit_sdf_bounds(GlassDrawContext& context, const Layer* layer, Surface* surface, bool a4, float a5, float a6,
                     float a7, float a8, float a9, float a10, float a11, float a12);

// The index tables, quads of four indices into the n x n grid, as 26B131 holds them. `kNinePartIndices`
// (0x18e10d404) is the 4 x 4 grid's nine quads, with slices at 16 (the four edges and the centre) and 32 (the centre);
// `kOnePartIndices` (0x18e10d44c) the 2 x 2 grid's quad; `kNinePartWithShadowIndices` (0x18e10d454) the 6 x 6 grid's,
// sliced at 0 (20 entries), 20 (16) and 36 (64).
extern const std::uint16_t kNinePartIndices[36];
extern const std::uint16_t kOnePartIndices[4];
extern const std::uint16_t kNinePartWithShadowIndices[100];

} // namespace Glassier::Material::Filter
