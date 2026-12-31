// The components' environment modifiers by name, declared on Runtime::Element (View.h): each sets its key below the element.
#include <Glassier/Components/Button.h>
#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/Canvas.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Runtime/View.h>

#include <limits>
#include <utility>

namespace Glassier::Runtime {

//@own: buttonStyle(_:) as ButtonStyleKey
Element Element::ButtonStyle(Components::ButtonStyle style) && { return std::move(*this).Environment<Components::ButtonStyleKey>(style); }

//@own: controlSize(_:) as ControlSizeKey
Element Element::ControlSize(Components::ControlSize size) && { return std::move(*this).Environment<Components::ControlSizeKey>(size).Environment<Components::ControlSizeStatedKey>(true); }

//@own: imageScale(_:) as ImageScaleKey
Element Element::ImageScale(Components::ImageScale scale) && { return std::move(*this).Environment<Components::ImageScaleKey>(scale); }
//@own: contentTransition(_:) as ContentTransitionKey
Element Element::ContentTransition(Components::ContentTransition transition) && { return std::move(*this).Environment<Components::ContentTransitionKey>(transition); }

//@own: buttonBorderShape(_:) as ButtonBorderShapeKey
Element Element::ButtonBorderShape(Components::ButtonBorderShape shape) && {
    return std::move(*this).Environment<Components::ButtonBorderShapeKey>(shape);
}

//@own: disabled(_:) as IsEnabledKey's opposite
Element Element::Disabled(bool disabled) && {
    Responder gestures;
    gestures.enabled = !disabled;
    return std::move(*this).Environment<Components::IsEnabledKey>(!disabled).Responds(std::move(gestures));
}

//@own: tint(_:) as TintKey
Element Element::Tint(std::optional<Color> color) && { return std::move(*this).Environment<TintKey>(color); }

//@re D SwiftUICore View.minimumScaleFactor(_:)
Element Element::MinimumScaleFactor(double factor) && { return std::move(*this).Environment<Components::MinimumScaleFactorKey>(factor); }

//@re D SwiftUICore View.lineLimit(_:)
Element Element::LineLimit(std::optional<int> limit) && { return std::move(*this).Environment<Components::LineLimitKey>(limit); }

//@own: multilineTextAlignment(_:) as TextAlignmentKey
Element Element::MultilineTextAlignment(Components::TextAlignment alignment) && { return std::move(*this).Environment<Components::TextAlignmentKey>(alignment); }

namespace {

constexpr Color kWhite{1.0f, 1.0f, 1.0f, 1.0f};

} // namespace

// A rounded rectangle is the layer's own corner, any other outline a mask.
//@re D SwiftUICore DisplayList.ViewUpdater.updateClipShapes
Element Element::ClipShape(const Components::ButtonBorderShape& shape) && {
    using Kind = Components::ButtonBorderShape::Kind;
    if (shape.kind == Kind::Circle) return std::move(*this).Mask(Components::Shape(Components::ShapeKind::Circle, kWhite));
    if (shape.kind == Kind::RoundedRectangleRadius) return std::move(*this).Clipped(shape.radius);
    return std::move(*this).Clipped(std::numeric_limits<double>::infinity());
}
//@re D SwiftUICore DisplayList.ViewUpdater.updateClipShapes
Element Element::ClipShape(std::function<Components::Path(Size)> outline) && {
    return std::move(*this).Mask(Components::Canvas([outline = std::move(outline)](Components::GraphicsContext& context, Size size) { context.Fill(outline(size), kWhite); }));
}

//@re D SwiftUICore View.border(_:width:)
Element Element::Border(const Color& color, double width) && {
    Components::ControlOverlay line;
    line.color = color, line.ring = width;
    return std::move(*this).Overlay(Components::Shape(Components::ShapeKind::Rectangle, std::move(line)));
}

} // namespace Glassier::Runtime
