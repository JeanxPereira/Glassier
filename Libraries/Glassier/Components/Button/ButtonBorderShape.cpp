#include <Glassier/Components/ButtonBorderShape.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Runtime/View.h>

#include <algorithm>
#include <stdexcept>

namespace Glassier::Components {

//@own: the glass button's rule from the environment, for the bordered controls that are drawn as fills
BorderShape ControlBorderShape(ControlSize controlSize) {
    const BorderShape shape = GlassButtonBorderShape(controlSize, false, DesignLibraryBorderShapeOf(Runtime::Env<ButtonBorderShapeKey>()));
    return shape == BorderShape::Circle ? BorderShape::Capsule : shape;
}

//@re D SwiftUI static ButtonBorderShape.automatic.getter
ButtonBorderShape ButtonBorderShape::Automatic() {
    return ButtonBorderShape{Kind::Automatic, 0.0}; // payload 0, tag 1
}

//@re D SwiftUI static ButtonBorderShape.capsule.getter
ButtonBorderShape ButtonBorderShape::Capsule() {
    return ButtonBorderShape{Kind::Capsule, 0.0}; // payload 1, tag 1
}

//@re D SwiftUI static ButtonBorderShape.roundedRectangle.getter
ButtonBorderShape ButtonBorderShape::RoundedRectangle() {
    return ButtonBorderShape{Kind::RoundedRectangle, 0.0}; // payload 2, tag 1
}

//@re D SwiftUI static ButtonBorderShape.roundedRectangle(radius:)
ButtonBorderShape ButtonBorderShape::RoundedRectangle(double radius) {
    return ButtonBorderShape{Kind::RoundedRectangleRadius, radius}; // the radius as the payload, tag 0
}

//@re D SwiftUI static ButtonBorderShape.circle.getter
ButtonBorderShape ButtonBorderShape::Circle() {
    return ButtonBorderShape{Kind::Circle, 0.0}; // payload 3, tag 1
}

//@re D SwiftUI ButtonBorderShapeKey.defaultValue
ButtonBorderShapeKey::Value ButtonBorderShapeKey::DefaultValue() {
    // The EnvironmentKey witness (0x19a518144, from the witness table at 0x1edaa1688) stores payload 0, tag 1: `.automatic`.
    return ButtonBorderShape::Automatic();
}

//@re D SwiftUI DesignLibraryBorderedButtonStyle.makeBody(configuration:)
DesignLibraryBorderShape DesignLibraryBorderShapeOf(const ButtonBorderShape& shape) {
    // 0x19b47c654: tag != 1 (the radius case) gives roundedRectangle; else the payload 0 automatic, 1 capsule, 2 roundedRectangle,
    // anything else (3, circle) circular.
    switch (shape.kind) {
    case ButtonBorderShape::Kind::Automatic: return DesignLibraryBorderShape::Automatic;
    case ButtonBorderShape::Kind::Capsule: return DesignLibraryBorderShape::Capsule;
    case ButtonBorderShape::Kind::RoundedRectangle:
    case ButtonBorderShape::Kind::RoundedRectangleRadius: return DesignLibraryBorderShape::RoundedRectangle;
    case ButtonBorderShape::Kind::Circle: return DesignLibraryBorderShape::Circular;
    }
    return DesignLibraryBorderShape::Circular;
}

//@re D DesignLibrary sub_195F7D3FC
double RoundedRectangleRadius(ControlSize controlSize) {
    // FMOV D12, #4.0 / #5.0 / #6.0 / #7.0, #9.0 for extraLarge, #6.0 for an unknown size (0x195f7d5d0..0x195f7d644).
    switch (controlSize) {
    case ControlSize::Mini: return 4.0;
    case ControlSize::Small: return 5.0;
    case ControlSize::Regular: return 6.0;
    case ControlSize::Large: return 7.0;
    case ControlSize::ExtraLarge: return 9.0;
    }
    return 6.0;
}

//@re D DesignLibrary sub_195F7D3FC
CornerStyle BorderShapeCornerStyle(BorderShape shape) {
    // RoundedRectangle and Capsule are both built with RoundedCornerStyle.continuous; the circle is Circle.path(in:).
    return shape == BorderShape::Circle ? CornerStyle::Circular : CornerStyle::Continuous;
}

//@re D DesignLibrary DesignLibrary.ResolvedControlBorderShape.path
Rect BorderShapeFrame(BorderShape shape, Rect rect) {
    if (shape != BorderShape::Circle) return rect;
    // Circle.path(in:): the square of the shorter side, centred (judged: 100 x 22 gives 39, 0, 22, 22).
    const double side = std::min(rect.width, rect.height);
    return Rect{rect.x + (rect.width - side) * 0.5, rect.y + (rect.height - side) * 0.5, side, side};
}

//@re D DesignLibrary DesignLibrary.ResolvedControlBorderShape.path
double BorderShapeCornerRadius(BorderShape shape, ControlSize controlSize, Rect rect, std::optional<double> radius) {
    // The rounded rectangle's box stores the control size's radius; Capsule.path(in:) half the shorter side (judged: 30 x 50
    // gives 15); the circle is a circle of the shorter side.
    if (shape == BorderShape::RoundedRectangle && radius) return std::clamp(*radius, 0.0, std::min(rect.width, rect.height) * 0.5);
    if (shape == BorderShape::RoundedRectangle) return RoundedRectangleRadius(controlSize);
    return std::min(rect.width, rect.height) * 0.5;
}

//@re D DesignLibrary DesignLibrary.ResolvedControlBorderShape.path
Material::SdfEffect::FixedRoundedRect BorderShapeRoundedRect(BorderShape shape, ControlSize controlSize, Rect rect, std::optional<double> radius) {
    // Judged (BorderShapeRoundedRect.txt): the box's cornerSize is (radius, 0), the kind byte 0, the style byte 1
    // (RoundedCornerStyle.continuous) for RoundedRectangle(cornerSize:style: .continuous) and Capsule(style: .continuous).
    if (shape == BorderShape::Circle)
        throw std::logic_error("BorderShapeRoundedRect: the circle's path is an ellipse; its SDF element is not read");
    Material::SdfEffect::FixedRoundedRect r;
    r.x = rect.x, r.y = rect.y, r.width = rect.width, r.height = rect.height;
    r.cornerWidth = BorderShapeCornerRadius(shape, controlSize, rect, radius);
    r.cornerHeight = 0.0;
    r.kind = 0;
    r.style = 1;
    return r;
}

} // namespace Glassier::Components
