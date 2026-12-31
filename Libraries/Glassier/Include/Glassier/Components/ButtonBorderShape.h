#pragma once

#include <Glassier/Components/GlassButtonMetrics.h>
#include <Glassier/Material/RoundedCorners.h>
#include <Glassier/Types.h>

#include <cstdint>

// The glass button's border shape on macOS 27.2.1 (26B131): SwiftUI's `buttonBorderShape` environment value, the
// DesignLibrary.ButtonBorderShape that DesignLibraryBorderedButtonStyle hands down, and the ResolvedControlBorderShape's path (a
// continuous rounded rectangle whose radius is the control size's, a continuous capsule, or a circle).
// Notes: DesignLibrary\GlassButton.md.
namespace Glassier::Components {

// SwiftUI.ButtonBorderShape: its Guts are a CGFloat payload with a tag byte at +8. roundedRectangle(radius:) is the payload case
// (tag 0); the four empty cases carry tag 1 and their number (the Kind's value) in the payload word.
struct ButtonBorderShape {
    enum class Kind : std::uint8_t { Automatic = 0, Capsule = 1, RoundedRectangle = 2, Circle = 3, RoundedRectangleRadius = 4 };
    Kind kind = Kind::Automatic;
    double radius = 0.0; // roundedRectangle(radius:)'s payload

    static ButtonBorderShape Automatic();
    static ButtonBorderShape Capsule();
    static ButtonBorderShape RoundedRectangle();
    static ButtonBorderShape RoundedRectangle(double radius);
    static ButtonBorderShape Circle();
    bool operator==(const ButtonBorderShape&) const = default;
};

// EnvironmentValues.buttonBorderShape (SwiftUI's ButtonBorderShapeKey): `.automatic` by default. Setting `.capsule` makes every
// button, pop-up button and segmented control below a capsule, whatever its size.
struct ButtonBorderShapeKey {
    using Value = ButtonBorderShape;
    static Value DefaultValue();
};

// DesignLibrary.ButtonBorderShape.Kind (one byte).
enum class DesignLibraryBorderShape : std::uint8_t { Automatic = 0, Capsule = 1, Circular = 2, RoundedRectangle = 3 };

// What DesignLibraryBorderedButtonStyle.makeBody writes into designLibraryButtonBorderShape from SwiftUI's buttonBorderShape.
// roundedRectangle(radius:) loses its radius: it becomes the rounded rectangle, whose radius is the control size's.
DesignLibraryBorderShape DesignLibraryBorderShapeOf(const ButtonBorderShape& shape);

// The shape of a control that is no glass button (a push button, a pop-up button, a segmented control, a tab view's header) in the environment of the body
// that asks: the glass button's own rule. A circle, which none of them is, makes a capsule.
BorderShape ControlBorderShape(ControlSize controlSize);

// SwiftUI.RoundedCornerStyle.
enum class CornerStyle : std::uint8_t { Circular, Continuous };

// The corner radius of ResolvedControlBorderShape.roundedRectangle(controlSize): 4, 5, 6, 7, 9 for mini..extraLarge.
double RoundedRectangleRadius(ControlSize controlSize);

// The corner style the shape's path is built with: continuous for the rounded rectangle and the capsule (the circle has none;
// circular is returned for it).
CornerStyle BorderShapeCornerStyle(BorderShape shape);

// The frame the shape's path takes in `rect`: the rect itself, or for the circle the centred square of the shorter side.
Rect BorderShapeFrame(BorderShape shape, Rect rect);

// The corner radius of the shape's path in `rect`: the control size's for the rounded rectangle, half the shorter side for the
// capsule and the circle.
// `radius`: a rounded rectangle's of the caller's own, no more than half the shorter side.
double BorderShapeCornerRadius(BorderShape shape, ControlSize controlSize, Rect rect, std::optional<double> radius = {});

// The FixedRoundedRect the shape's path holds in `rect` (Path storage 2, the record at its box +16): the rounded rectangle and
// the capsule are kind 0 with the continuous style (1), their corner width the radius above and their corner height 0. The
// circle's path is an ellipse, not a FixedRoundedRect: std::logic_error.
Material::SdfEffect::FixedRoundedRect BorderShapeRoundedRect(BorderShape shape, ControlSize controlSize, Rect rect, std::optional<double> radius = {});

} // namespace Glassier::Components
