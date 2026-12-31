#pragma once

// Core Animation's rectangle emitters as 26B131 has them (Glassier-Evidence Notes/QuartzCore/NinePartRect26B131.md,
// RenderLayerGraph26B131.md §Fractional positions): the nine-part and n-part grids with their edge antialiasing and
// skipped corners, the centre drawn apart, fill_rect, fill_color_rect, fill_rect_tex's one-quad and translation paths,
// and the filter bits that pick between them. They write into the frame's vertex array and draw through its flush.

#include "Material/Filter/OnePartRect.h"
#include <Glassier/Material/Transform.h>

#include <cstdint>

namespace Glassier::Render {

class Frame;

namespace F = Material::Filter;

// transform_filter_bits: 1 / 8 the translation off the pixel grid in x / y (9 for a matrix that is not rectilinear),
// 2 / 4 the x scale below / above `px` by more than 0.001, 0x10 / 0x20 the same for y against `py`.
std::uint32_t TransformFilterBits(const F::Transform& transform, double px, double py);
// rect_filter_bits: `bits` with 1 / 8 added when a corner of the rectangle under the transform is off the pixel grid.
std::uint32_t RectFilterBits(const F::Rect& rect, const F::Transform& transform, std::uint32_t bits, double px, double py);

// MetalContext::function_change_threshold: the inner area at which a centre is drawn apart.
double FunctionChangeThreshold(const F::GlassDrawContext& context);

void ClampNinePartRect(double xs[4], double ys[4], float* s, float* t, float* u, float* v);

// emit_nine_part_rect: `xs`, `ys` the grid's lines; `s`, `t` texcoord0 per column / row, `u`, `v` texcoord1 (each may
// be null); `flags` the skipped corners (bits 19..22), bit 23, a corner order (24..31), 0x800 / 0x2000 / 0x4000 the
// centre, 0x8000 the surround.
void EmitNinePartRect(F::GlassDrawContext& context, const F::RectState& state, const double xs[4], const double ys[4],
                      const float* s, const float* t, const float* u, const float* v, std::uint32_t flags);

// emit_n_part_rect: `nx` by `ny` cells over `xs[nx + 1]`, `ys[ny + 1]`.
void EmitNPartRect(F::GlassDrawContext& context, const F::RectState& state, int nx, int ny, const double* xs,
                   const double* ys, const float* s, const float* t, const float* u, const float* v, std::uint32_t flags);

// emit_eight_part_rect, emit_twenty_four_part_rect, emit_twenty_part_rect: the stroke grids (4 by 4, 6 by 6, 6 by 6), texcoord0 and 1
// through `s`, `t`, `u`, `v`; `flags` as for EmitNinePartRect.
void EmitEightPartRect(F::GlassDrawContext& context, const F::RectState& state, const double xs[4], const double ys[4],
                       const float s[4], const float t[4], const float u[4], const float v[4], std::uint32_t flags);
void EmitTwentyFourPartRect(F::GlassDrawContext& context, const F::RectState& state, const double xs[6], const double ys[6],
                            const float s[6], const float t[6], const float u[6], const float v[6], std::uint32_t flags);
void EmitTwentyPartRect(F::GlassDrawContext& context, const F::RectState& state, const double xs[6], const double ys[6],
                        const float s[6], const float t[6], const float u[6], const float v[6], std::uint32_t flags);
// The 8 by 8 grid stroke_round_rect draws for a curved corner (64 vertices, 72 with skipped corners).
void EmitStrokeRing(F::GlassDrawContext& context, const F::RectState& state, const double xs[8], const double ys[8],
                    const float s[8], const float t[8], const float u[8], const float v[8], std::uint32_t flags);

// rect_nine_part_source_xy: edge cells two target pixels wide; returns the rectangle's area in target pixels.
double RectNinePartSourceXy(const F::Rect& rect, const F::Transform& transform, double xs[4], double ys[4]);

// fill_rect: the colour form; fill_color_rect: `rgba` as 0xRRGGBBAA, not premultiplied, under blend 3.
void FillRect(Frame& context, const F::RectState& state);
void FillColorRect(Frame& context, const F::RectState& state, std::uint32_t rgba);

// fill_rect_tex: the texture bound on unit 0 over the rectangle, `q` its coordinates (x0, y0, x1, y1).
void FillRectTex(Frame& context, const F::RectState& state, const float q[4]);

} // namespace Glassier::Render
