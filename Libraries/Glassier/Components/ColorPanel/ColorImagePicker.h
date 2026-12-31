#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

// The colour panel's Image Palettes picker as macOS 27.2.1 (26B131) draws it (Notes: AppKit\ColorPickerImage26B131.md): NSColorPickerUserView,
// a picture stretched over the view's integral bounds, clipped to a rounded rectangle of radius 6 over controlBackgroundColor and rimmed by a
// 2 pt systemFillColor stroke of which the inner 1 pt shows; the crosshair NSColorPickerPointer at the chosen point, on the backing pixels; a
// press, each step of its drag and its release take the picture's colour there. Points in this header are the view's own, y up, as AppKit's.
namespace Glassier::Components {

// The point kept inside the bounds whose four corners are rounded 6 (_adjustPointToBounds:): in a corner square, farther than 6 from the
// corner's centre, it goes onto the circle; elsewhere it is clamped to [min, max - 1] on each axis.
Point ColorImageClamp(Point point, Size bounds);
// The picture's colour at a point of a view `bounds` big that the picture is stretched over, opaque white without a picture (color,
// _getColorFromImageAtPoint:). The pixel is the one the point falls in (NSReadPixel's rounding is not read: seam ImageReadPixel).
Color ColorImageAt(const Image* picture, Point point, Size bounds);

// The picker on the Runtime: the palette pop-up (Spectrum, then the pictures a person adds: none here) and the options pull-down, both disabled
// as the nib makes them (nothing enables them when no picture of the person's is found), and the view 10 below them. `point` is the
// crosshair's, kept by the caller (none: the middle, at the first drawing); `changed` is told the colour and the point a press, a drag or its
// release takes, with `tracking` while the press holds.
struct ColorImagePickerView {
    std::shared_ptr<const Image> picture, pointer;
    std::shared_ptr<std::optional<Point>> point;
    std::function<void(Color, bool tracking)> changed;
    Runtime::Element body();
};

inline constexpr const char* ColorImageKind = "ColorImage";

void AppendColorImages(Runtime::DrawSpan list, Point origin, double scale, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
