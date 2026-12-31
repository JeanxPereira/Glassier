#include <Glassier/Components/MaterialFill.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/LayerView.h>
#include <Glassier/Runtime/View.h>

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>


namespace Glassier::Components {

namespace {

// The fill's layers under one of a leaf's.
struct FilledLayers {
    Render::Layer root;
    MaterialFill fill;
    Render::Layer& Root() { return root; }
};

struct MaterialBackgroundView {
    FillMaterial material;
    std::optional<ButtonBorderShape> shape;   // none: the whole rectangle
    //@re D SwiftUICore Material._apply(to:)
    Runtime::Element body() const {
        // Of them all only the bar's changes with the window.
        const bool active = material != FillMaterial::Bar || Runtime::Env<AppearsActiveKey>();
        const Appearance appearance = Runtime::Env<AppearanceKey>();
        const auto update = [material = material, shape = shape, active, appearance](FilledLayers& layers, const LayerFrame& frame) -> NextFrame {
            using Kind = ButtonBorderShape::Kind;
            const double side = std::min(frame.size.width, frame.size.height);
            Rect place{0.0, 0.0, frame.size.width, frame.size.height};
            if (shape && shape->kind == Kind::Circle) place = {(frame.size.width - side) * 0.5, (frame.size.height - side) * 0.5, side, side};
            const double radius = !shape ? 0.0 : shape->kind == Kind::RoundedRectangleRadius ? std::min(shape->radius, side * 0.5) : side * 0.5;
            layers.fill.Update(place, radius, shape && shape->kind != Kind::Circle, material, appearance, 1.0, active);
            std::vector<Render::Layer*> order;
            layers.fill.AppendTo(order);
            ArrangeSublayers(layers.root, order);
            return false;
        };
        return LayerView<FilledLayers>([](Render::Context&) { return std::make_unique<FilledLayers>(); }, update);
    }
};

} // namespace

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@re D SwiftUI View.background(_:ignoresSafeAreaEdges:)
Element Element::Background(Components::FillMaterial material) && { return std::move(*this).Background(Element(Components::MaterialBackgroundView{material, std::nullopt}).IgnoresSafeArea()); }

//@re D SwiftUI View.background(_:in:fillStyle:)
Element Element::Background(Components::FillMaterial material, const Components::ButtonBorderShape& shape) && {
    return std::move(*this).Background(Element(Components::MaterialBackgroundView{material, shape}));
}

} // namespace Glassier::Runtime
