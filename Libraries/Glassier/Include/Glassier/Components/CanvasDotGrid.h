#pragma once

#include <Glassier/Types.h>

// Freeform's canvas dot grid on macOS 27.2.1 (26B131), CRLCanvasDotGridLayer: a tile of dots drawn once by Core Graphics and repeated over
// the bounds by two replicator layers. Notes: Settings\SettingsWindow26B131.md, section 5.
namespace Glassier::Components {

// The distance between dot centres at a view scale of 1 (+[CRLCanvasDotGridLayer kCRLUnscaledSpacingBetweenDotCenters]).
inline constexpr double CanvasDotSpacing = 25.0;

// The dot's diameter in points for a view scale (scaledDotDiameter).
double CanvasDotDiameter(double viewScale);
// The tile layer's opacity for a view scale (opacityForViewScale).
double CanvasDotGridOpacity(double viewScale);

// The tile (dotGridImageStorage): `dots` by `dots` dots `spacing` points apart, the first centre `firstCentre` in from the tile's lower
// left corner, in an image `sidePx` pixels square.
struct CanvasDotTile {
    int dots = 0;
    int sidePx = 0;
    double spacing = 0.0, firstCentre = 0.0, diameter = 0.0;
    double contentsScale = 1.0;
};
CanvasDotTile CanvasDotTileFor(double viewScale, double contentsScale);
// The tile's pixels, premultiplied: black dots, white ones on the dark canvas, each a filled ellipse as Core Graphics draws it in its upward
// space (the image's top row is its highest).
Image CanvasDotTileImage(const CanvasDotTile& tile, double contentsScale, bool dark);

// Where the tiles go (layoutSublayers): the first tile's top-left corner, its size in points, the replicators' step and counts, and the tile
// layer's opacity. `origin` is the canvas origin's place in the layer (the delegate's offsets, zero for a canvas that does not scroll).
struct CanvasDotGridLayout {
    Point origin;
    double tileSize = 0.0, step = 0.0;
    int columns = 0, rows = 0;
    double opacity = 0.0;
};
CanvasDotGridLayout LayOutCanvasDotGrid(const CanvasDotTile& tile, double viewScale, Point origin, Size bounds);

// The canvas under the dots (+[CRLAdaptiveCanvasHelper canvasBackgroundColorFor:]): white, or textBackgroundColor resolved in DarkAqua.
Color CanvasBackgroundColor(bool dark);

} // namespace Glassier::Components
