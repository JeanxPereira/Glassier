#pragma once

// The passes of a Gaussian blur on a frame (Glassier-Evidence Notes/QuartzCore/GaussianBlur26B131.md): the plan of
// create_blur_surface_internal (Material::Blur::PlanGaussianBlur) drawn as BlurState's methods draw it, and
// upsample_blur_surface's bilinear copy. Read: each pass's texture function and its arguments. Not read, and Glassier's:
// the surfaces PingPongState attaches (one per pass, RGBA16Float), the passes' quads, the edges (the source copied into a
// surface kGaussianBlurPad pixels larger on each side and transparent there, rounded up to the plan's downsample) and the
// draw state's texel pair (bind_surface's 1 / width, 1 / height).

#include "Material/Blur/GaussianBlur.h"
#include <Glassier/Render/Types.h>

#include <cstdint>
#include <span>

namespace Glassier::Render {

class Frame;
struct Surface;

// The flags of the blur's own surfaces: RGBA16Float, flag 0x10 of SurfacePixelFormat, so no pass rounds to 8 bits.
inline constexpr std::uint32_t kGaussianBlurSurfaceFlags = 0x10;
// The transparent margin around the source in the first surface.
inline constexpr int kGaussianBlurPad = 32;

// `source` copied into `padded` at (pad, pad) and each step of `plan` drawn into the next of `targets` (sized by the step's
// factors), without the upsample; the caller makes and releases the surfaces. Returns the last surface drawn, whose pixel (x, y) is the
// blurred source's at (x * factorX - pad, y * factorY - pad) from its corner. `divides` is BlurState's edge mode 2 (inputNormalizeEdges): each
// narrow pass is divided by its alpha, so that what is past the source weighs nothing. `hard` is its edge mode 1 (inputHardEdges), with `pad` 0: that
// part of the source alone, in its pixels from its corner, and past it the texels of its edge.
Surface* DrawGaussianBlurSteps(Frame& frame, Surface* source, const Material::Blur::GaussianBlurPlan& plan, int pad, Surface* padded,
                               std::span<Surface* const> targets, bool divides = false, const Bounds* hard = nullptr);
// BlurState::in_place_color_matrix: `surface` (the blur's last, RGBA16Float) read at each pixel through the matrix's texture
// function and written back (image function 42).
void DrawBlurColorMatrix(Frame& frame, Surface* surface, const float matrix[20]);
// The part (s0, t0) to (s1, t1) of `from`, in its pixels from its corner, drawn over the whole of `to` by one bilinear tap a pixel.
void DrawBilinearCopy(Frame& frame, Surface* from, Surface* to, float s0, float t0, float s1, float t1);

} // namespace Glassier::Render
