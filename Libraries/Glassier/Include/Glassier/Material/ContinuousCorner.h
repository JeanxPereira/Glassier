#pragma once

#include <vector>

#include <Glassier/Types.h>

// The continuous rounded rectangle of AppKit and the window corner mask built from it.
// Notes: AppKit\WindowFrame.md "Continuous corner path", "Corner radius and curve".
namespace Glassier::Material {

// Move and Line use p[0]. Cubic uses p[0] = control1, p[1] = control2, p[2] = end point.
struct PathSegment {
    enum class Kind { Move, Line, Cubic } kind;
    Point p[3];
};

// The path of NS_CGPathAddContinuousRoundedRect: four corners in the order 1, 2, 8, 4, starting at
// the rect's (x, y) corner, closed by a final Line back to the first Move point. Coordinates are
// laid out exactly as AppKit lays them out from the rect's x, y, width and height; the shape is
// symmetric, so a y-down rect needs no flip.
std::vector<PathSegment> ContinuousRoundedRect(Rect rect, double radius);
// The same with a radius for each corner, of a y-down rect.
struct CornerRadii {
    double topLeft = 0.0, topRight = 0.0, bottomRight = 0.0, bottomLeft = 0.0;
};
std::vector<PathSegment> ContinuousRoundedRect(Rect rect, const CornerRadii& radii);

// The (2c + 1) square coverage image, c = round(25 * scale) pixels. Pixels are premultiplied red,
// (coverage, 0, 0, coverage): only coverage is used.
Image CornerMaskImage(double scale);

// The window's inner rim (the Shadow layer's border, drawn over the window: SkyLight\WindowShadowRendering.md "The border") in the
// squares of CornerMaskImage(scale): the coverage of a stroke of `widthPt` inside the window's edge, the outer edge the window's
// continuous rounded rectangle and the inner one that rectangle inset by the width with its radius less the width
// (stroke_round_rect's outer radius R, inner R - width). Same side and layout as CornerMaskImage(scale); channel 3 is the coverage.
Image CornerBorderImage(double scale, double widthPt);

// The side of CornerMaskImage(scale) in pixels, 2c + 1, without making the image.
int CornerMaskSide(double scale);

// Coverage 0 to 1, row-major, of a body of the given pixel size: the nine-part stretch of
// CornerMaskImage(scale).
std::vector<float> BodyMask(int widthPx, int heightPx, double scale);

// BodyMask a row at a time, without the whole mask: BodyMaskSourceRow is the row of CornerMaskImage(scale) row y of the body is
// stretched from (rows of one source row are the same row), BodyMaskRow writes row y of BodyMask(widthPx, heightPx, scale) to
// `out` (widthPx values).
int BodyMaskSourceRow(int y, int heightPx, double scale);
void BodyMaskRow(int widthPx, int heightPx, double scale, int y, float* out);

} // namespace Glassier::Material
