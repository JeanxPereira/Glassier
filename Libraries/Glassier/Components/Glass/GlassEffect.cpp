#include <Glassier/Components/GlassEffect.h>

#include "Components/Glass/GlassPress.h"

#include <utility>

namespace Glassier::Components {

namespace {

//@own: a leaf as large as it is proposed
Size Proposed(const Runtime::ProposedSize& proposal) { return {proposal.width.value_or(10.0), proposal.height.value_or(10.0)}; }

struct GlassEffectView {
    Runtime::Element content;
    Glass glass;
    ButtonBorderShape shape;
    Runtime::State<GlassPress> press = GlassPress{};
    Runtime::State<std::optional<Appearance>> adapted = std::optional<Appearance>();

    // DefaultGlassEffectShape is a capsule.
    //@own: the glass's leaf behind the view, and the mark of the view's end over it
    Runtime::Element body() {
        const std::shared_ptr<const GlassButtonDrawing> drawn = GlassPressDrawing(*press, glass, shape, [adapted = adapted](std::optional<Appearance> scheme) mutable {
            if (*adapted != scheme) adapted = scheme;
        });
        Runtime::Element view = Runtime::Element(content)
                                    .Environment<AppearanceKey>(adapted->value_or(drawn->appearance))
                                    .Background(GlassPressLeaf(drawn))
                                    .Overlay(GlassPressEnd(*press));
        if (!glass.isInteractive) return view;
        return std::move(view).ContentShape().SimultaneousGesture(GlassPressGesture(press->motion, drawn));
    }
};

} // namespace

//@own: the glass of a glassEffect with what it keeps
std::shared_ptr<const GlassButtonDrawing> GlassPressDrawing(const GlassPress& press, const Glass& glass, const ButtonBorderShape& shape,
                                                            std::function<void(std::optional<Appearance>)> adapted) {
    auto effect = std::make_shared<GlassEffectDrawing>();
    effect->motion = press.motion, effect->mark = press.mark, effect->adapted = std::move(adapted);
    auto drawing = std::make_shared<GlassButtonDrawing>();
    drawing->style = ButtonStyle::GlassStyle(glass);
    switch (DesignLibraryBorderShapeOf(shape)) {
    case DesignLibraryBorderShape::Circular: drawing->shape = BorderShape::Circle; break;
    case DesignLibraryBorderShape::RoundedRectangle: drawing->shape = BorderShape::RoundedRectangle; break;
    default: drawing->shape = BorderShape::Capsule; break;
    }
    if (shape.kind == ButtonBorderShape::Kind::RoundedRectangleRadius) drawing->cornerRadius = shape.radius;
    drawing->controlSize = Runtime::Env<ControlSizeKey>();
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->container = Runtime::Env<GlassContainerKey>();
    drawing->diffusion = Runtime::Env<GlassDiffusionKey>();
    drawing->effect = std::move(effect);
    return drawing;
}

//@own: the leaf of the glass
Runtime::Element GlassPressLeaf(std::shared_ptr<const GlassButtonDrawing> drawing) {
    Runtime::LeafOptions leaf;
    leaf.kind = GlassButtonKind, leaf.sizing = Proposed, leaf.payload = std::move(drawing);
    return Runtime::Leaf(std::move(leaf));
}

//@own: the leaf of the mark
Runtime::Element GlassPressEnd(const GlassPress& press) {
    Runtime::LeafOptions end;
    end.kind = GlassEffectEndKind, end.sizing = [](const Runtime::ProposedSize&) { return Size{}; }, end.payload = press.mark;
    return Runtime::Leaf(std::move(end)).AllowsHitTesting(false);
}

//@own: the press as the glass's motion takes it
Runtime::Gesture GlassPressGesture(std::shared_ptr<GlassButtonMotion> motion, std::shared_ptr<const GlassButtonDrawing> drawing, Point offset) {
    Runtime::Gesture press = Runtime::DragGesture(0.0);
    press.updating = [motion = std::move(motion), drawing = std::move(drawing), offset](const Runtime::DragValue* value) {
        motion->Follow(value ? std::optional(Point{offset.x + value->location.x, offset.y + value->location.y}) : std::nullopt, *drawing);
    };
    return press;
}

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@own: glassEffect() { .regular, DefaultGlassEffectShape }
Element Element::GlassEffect() && { return std::move(*this).GlassEffect(Components::Glass::Regular()); }

//@own: glassEffect(_:)
Element Element::GlassEffect(const Components::Glass& glass) && { return std::move(*this).GlassEffect(glass, Components::ButtonBorderShape::Capsule()); }

// The identity glass is none at all.
//@own: glassEffect(_:in:)
Element Element::GlassEffect(const Components::Glass& glass, const Components::ButtonBorderShape& shape) && {
    if (glass.variant == Components::Glass::Variant::Identity) return std::move(*this);
    return Components::GlassEffectView{std::move(*this), glass, shape};
}

} // namespace Glassier::Runtime
