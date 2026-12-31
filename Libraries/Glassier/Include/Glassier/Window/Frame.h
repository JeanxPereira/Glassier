#pragma once

#include <Glassier/Types.h>

#include <string>

// The window's shadow and rim in one image the size of the body plus its margins; the body is the render tree's. Notes:
// SkyLight\WindowShadowRendering.md "QuartzCore: the rim" (render_background draws the shadow, then the rim).
namespace Glassier::Window {

struct FrameInput {
    int bodyWidthPx, bodyHeightPx;
    double scale;
    Appearance appearance;
    ActiveState state;
    // The window in full screen (Notes: AppKit\FullScreen.md): no shadow nor rim.
    bool fullScreen = false;
};

struct FrameLayers {
    Image shadow;
    Image body;
    Margins marginPx;
};

// Shadow, then rim, in `layers.shadow` (body plus margins), the margins in `layers.marginPx`; `layers.body` is left empty for the caller's.
// A body below the minimum, or one the shadow or rim cannot paint, sets *error to a line starting "NOT VERIFIED:", leaves the layers
// empty and returns false.
bool PaintFrameShadow(const FrameInput& input, FrameLayers& layers, std::string* error);

// The body composited over `shadow` at (marginPx.left, marginPx.top).
Image Flatten(const FrameLayers& layers);

// The two layers go to two windows, the body window over the shadow window. Where the body's alpha
// is exactly 1 the body replaces whatever is under it, so the shadow window's pixels there are
// never part of the result; they are made transparent, so that when the body window lags (or is
// not there yet) the shadow image does not show a veil where the body should be. The body's
// anti-aliased edge (alpha below 1) keeps its shadow pixels: shadow window then body window gives
// the same result as Flatten. The body's alpha is the window's corner mask at `scale`, its top-left at (marginPx.left, marginPx.top).
void CutBodyOutOfShadow(Image& shadow, int bodyWidthPx, int bodyHeightPx, double scale, const Margins& marginPx);

} // namespace Glassier::Window
