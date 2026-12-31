#pragma once

#include <Glassier/Types.h>
#include <Glassier/Window/Metrics.h>

#include <array>

// Resize zones and non-client regions of the template window, for a body (0, 0, W, H) in points,
// top-left origin, y down. Notes: AppKit\WindowBehavior.md "Resize zones".
namespace Glassier::Window {

enum class Zone {
    Transparent,
    Client,
    Caption,
    Left,
    Right,
    Top,
    Bottom,
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight
};

// Right, top-right, top, top-left, left, bottom-left, bottom, bottom-right. A rectangle of zero
// or negative extent is the zero rectangle.
std::array<Rect, 8> ResizeRects(Size body);

// `control`: whether the content has a control at the point. The order is AppKit's for a press (Notes: AppKit\EventDispatch26B131.md section 1):
// the window's resize edges, then the view under the pointer, and the title bar that drags the window only where neither is.
Zone HitTest(Size body, Point p, bool resizable, const TitlebarToolbar& toolbar = {}, bool control = false);

} // namespace Glassier::Window
