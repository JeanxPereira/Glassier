#pragma once

#include <Glassier/Material/WindowShadow.h>
#include <Glassier/Types.h>

// The outer rim of the window: a band of rimWidth points outside the body, drawn by QuartzCore's
// emit_rim_rounded_rect. Notes: SkyLight\WindowShadowRendering.md "QuartzCore: the rim". The
// border (inner rim) is not built: its outer edge (the 1.0 pt border growth) is open item 4.6.
namespace Glassier::Material {

// supercircle_field_image(p) with the selector s = 0: the signed field in units of R, zero on the
// supercircle's edge, positive outside.
double SupercircleField(Point p);

// sdf_rim's coverage cov (the stage result is cov x colour). fw is floored at 1e-4.
double RimCoverage(double d, double W, double fw, bool soft);

// Adds the rim, premultiplied, around the body rectangle given in target pixels. Throws
// std::runtime_error("NOT VERIFIED: ...") when min(width, height) / R is below 2 (the field's
// second branch is unread).
void PaintRim(Image& target, Rect bodyPx, const ShadowLayerProperties& properties, double scale);

} // namespace Glassier::Material
