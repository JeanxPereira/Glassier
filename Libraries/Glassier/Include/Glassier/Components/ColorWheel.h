#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <functional>
#include <memory>
#include <vector>

// The colour panel's wheel as macOS 27.2.1 (26B131) draws it (Notes: AppKit\ColorPickerWheel26B131.md): NSColorPickerWheelView, a square
// whose circle (its side minus 2) is CoreImage's CIHueSaturationValueGradient (CI::sw_hsvwheeldithered: hue by the angle, red at +x
// growing counter-clockwise, saturation by the distance, white in the middle), clipped and rimmed by a 2 pt systemFillColor stroke of which
// the inner 1 pt shows; the marker NSColorPickerPointer over it. Points in this header are the view's own, y up, as AppKit's are.
namespace Glassier::Components {

// Hue, saturation and brightness, each 0 to 1.
struct ColorHSB {
    double hue = 0.0, saturation = 0.0, brightness = 1.0;
    bool operator==(const ColorHSB&) const = default;
};

// The generator's picture at value 1, softness 1, dither 1: ceil(2 radius) pixels square, the circle's centre at (radius, radius), premultiplied
// sRGB, top row first. `radius` is in pixels.
Image ColorWheelImage(double radius);

// The marker's place for a hue and saturation in a view `side` points wide (_pointFromColor:).
Point ColorWheelPoint(double side, double hue, double saturation);
// The hue and saturation of a place in the view (_brightColorFromPoint:fullBrightness:).
ColorHSB ColorWheelHSB(Point point, double side, double brightness);
// Whether `point` is inside the circle; when it is not, it is moved onto the rim (_pointInPicker:).
bool ColorWheelInside(Point& point, double side);

// The colour of hue, saturation and brightness, straight sRGB (_NXHSBToRGB, not read: the usual HSB model, seam NXHSBToRGB).
Color ColorFromHSB(const ColorHSB& hsb, float alpha);
// A colour's hue, saturation and brightness (NSColor's hueComponent and the others, the usual HSB model, seam NXHSBToRGB).
ColorHSB HSBOfColor(const Color& color);

struct ColorWheelDrawing {
    ColorHSB hsb;
    Point marker;   // the marker's place, y up
    std::shared_ptr<const Image> wheel, pointer;
    Appearance appearance = Appearance::Light;
};

// The wheel on the Runtime, the square of the smaller side it is offered (180 at least, 1 pt margins inside it). `hsb` is the caller's;
// `changed` is told the hue and saturation a press, a drag or an arrow asks for (brightness unchanged), with `tracking` while a press holds.
struct ColorWheelView {
    ColorHSB hsb;
    std::shared_ptr<const Image> pointer;   // AppKit's NSColorPickerPointer at the display's scale
    std::function<void(ColorHSB, bool tracking)> changed;
    Runtime::Element body();
};

inline constexpr const char* ColorWheelKind = "ColorWheel";
// NSColorPickerWheel.nib: the holder's least side.
inline constexpr double ColorWheelMinimumSide = 180.0;

void AppendColorWheels(Runtime::DrawSpan list, Point origin, double scale, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
