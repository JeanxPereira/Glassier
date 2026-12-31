// Freeform's canvas dot grid (CanvasDotGrid.h; Notes\Settings\SettingsWindow26B131.md, section 5). Addresses are Freeform.app's.
#include <Glassier/Components/CanvasDotGrid.h>

#include <algorithm>
#include <cmath>

namespace Glassier::Components {

namespace {

//@re D Freeform TSUMix
double Mix(double from, double to, double t) { return from + (to - from) * t; }

//@re D Freeform TSUNormalize
double Normalize(double value, double low, double high) { return (value - low) / (high - low); }

} // namespace

// Below 0.1 and from 4 on the function returns the value already in place: 1 and 5.
//@re D Freeform sub_100E30DD4
double CanvasDotDiameter(double s) {
    if (s < 0.1) return 1.0;
    if (s < 0.25) return Mix(1.0, 2.0, Normalize(s, 0.1, 0.25));
    if (s < 1.0) return 2.0;
    if (s < 2.0) return Mix(2.0, 4.0, Normalize(s, 1.0, 2.0));
    if (s < 4.0) return Mix(4.0, 5.0, Normalize(s, 2.0, 4.0));
    return 5.0;
}

//@re D Freeform sub_100E30FD0
double CanvasDotGridOpacity(double s) {
    if (s < 0.25) return 0.1;
    if (s < 0.5) return Mix(0.1, 0.15, Normalize(s, 0.25, 0.5));
    if (s < 1.0) return Mix(0.15, 0.25, Normalize(s, 0.5, 1.0));
    if (s < 2.0) return Mix(0.25, 0.2, Normalize(s, 1.0, 2.0));
    if (s < 4.0) return Mix(0.2, 0.15, Normalize(s, 2.0, 4.0));
    return 0.15;
}

// A layer that does not scale with the canvas: 256 pixels of dots, whole dots only.
//@re D Freeform sub_100E3120C
CanvasDotTile CanvasDotTileFor(double viewScale, double contentsScale) {
    CanvasDotTile tile;
    tile.contentsScale = contentsScale;
    tile.spacing = viewScale * CanvasDotSpacing;
    tile.diameter = CanvasDotDiameter(viewScale);
    const double dots = std::floor(256.0 / contentsScale / tile.spacing);
    if (dots <= 0.0) return tile;
    tile.dots = static_cast<int>(dots);
    tile.sidePx = static_cast<int>(std::ceil(contentsScale * (tile.spacing * dots)));
    tile.firstCentre = std::floor(tile.spacing * 0.5);
    return tile;
}

// CGContextFillEllipseInRect at each centre, the context scaled by the contents scale; a pixel takes the part of it the ellipse covers,
// measured on a 16 by 16 grid of samples.
//@re D Freeform sub_100E3120C
Image CanvasDotTileImage(const CanvasDotTile& tile, double contentsScale, bool dark) {
    Image image = Image::Make(tile.sidePx, tile.sidePx);
    if (tile.dots == 0) return image;
    const double radius = tile.diameter * 0.5 * contentsScale;
    const float shade = dark ? 1.0f : 0.0f;
    constexpr int kSamples = 16;
    for (int i = 0; i < tile.dots; ++i) {
        for (int j = 0; j < tile.dots; ++j) {
            const double cx = (tile.firstCentre + tile.spacing * j) * contentsScale;
            const double cy = (tile.firstCentre + tile.spacing * i) * contentsScale;   // upward, from the image's bottom
            const int x0 = std::max(0, static_cast<int>(std::floor(cx - radius)));
            const int x1 = std::min(tile.sidePx, static_cast<int>(std::ceil(cx + radius)));
            const int y0 = std::max(0, static_cast<int>(std::floor(cy - radius)));
            const int y1 = std::min(tile.sidePx, static_cast<int>(std::ceil(cy + radius)));
            for (int py = y0; py < y1; ++py) {
                for (int px = x0; px < x1; ++px) {
                    int inside = 0;
                    for (int sy = 0; sy < kSamples; ++sy) {
                        for (int sx = 0; sx < kSamples; ++sx) {
                            const double dx = px + (sx + 0.5) / kSamples - cx, dy = py + (sy + 0.5) / kSamples - cy;
                            if (dx * dx + dy * dy <= radius * radius) ++inside;
                        }
                    }
                    if (inside == 0) continue;
                    const float alpha = static_cast<float>(inside) / (kSamples * kSamples);
                    float* pixel = image.Pixel(px, tile.sidePx - 1 - py);
                    pixel[0] = pixel[1] = pixel[2] = shade * alpha;
                    pixel[3] = alpha;
                }
            }
        }
    }
    return image;
}

// The outer replicator's frame is the tile's: its origin the canvas origin snapped to the spacing, less the first centre's inset.
//@re D Freeform sub_100E31708
CanvasDotGridLayout LayOutCanvasDotGrid(const CanvasDotTile& tile, double viewScale, Point origin, Size bounds) {
    CanvasDotGridLayout layout;
    const double spacing = viewScale * CanvasDotSpacing;
    layout.origin = {std::fmod(origin.x, spacing) - tile.firstCentre, std::fmod(origin.y, spacing) - tile.firstCentre};
    layout.tileSize = tile.dots > 0 ? tile.sidePx / tile.contentsScale : 0.0;
    layout.step = spacing * tile.dots;
    if (layout.step > 0.0) {
        layout.rows = static_cast<int>(std::ceil(bounds.height / layout.step));
        layout.columns = static_cast<int>(std::ceil(bounds.width / layout.step));
    }
    layout.opacity = CanvasDotGridOpacity(viewScale);
    return layout;
}

// textBackgroundColor is ff ff ff ff in Aqua.car and 1e 1e 1e ff in DarkAqua.car.
//@re D Freeform sub_1011CE5C8
Color CanvasBackgroundColor(bool dark) {
    if (!dark) return {1.0f, 1.0f, 1.0f, 1.0f};
    constexpr float kGrey = 30.0f / 255.0f;
    return {kGrey, kGrey, kGrey, 1.0f};
}

} // namespace Glassier::Components
