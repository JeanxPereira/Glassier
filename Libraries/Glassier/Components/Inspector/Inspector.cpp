#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/SplitView.h>
#include <Glassier/Components/ViewTree.h>
#include <Glassier/Runtime/View.h>

#include <limits>
#include <utility>
#include <vector>

// inspector(isPresented:content:) (Notes\SwiftUI\Inspector26B131.md): the column's glass is the split view's, without a corner and without an
// inset, half a point of divider at its leading edge. The column keeps its width while it comes and goes.
//
// Open seams: InspectorDrag (the divider that is dragged past half of the column to put it away), InspectorGrowsWindow (a window too narrow for
// the two grows), InspectorOverlay (a content that adjusts its safe area runs under the glass).
namespace Glassier::Components {

namespace {

// NSAnimationContext's duration, which a split view's item collapses in.
constexpr double InspectorDuration = 0.25;
constexpr double InspectorDividerWidth = 0.5;

struct InspectorView {
    Runtime::Element content, inspector;
    Runtime::Binding<bool> shown;
    double width;
    //@own: the view, and the column beside it while it shows
    Runtime::Element body() const {
        constexpr double Any = std::numeric_limits<double>::infinity();
        const bool shows = shown.Get();
        std::vector<Runtime::Element> columns{Runtime::Element(content).Frame({.maxWidth = Any, .maxHeight = Any}).Id("content")};
        if (shows)
            columns.push_back(Runtime::Element(inspector)
                                  .Frame({.width = width})
                                  .Frame({.maxHeight = Any})
                                  .Overlay(Shape(ShapeKind::Rectangle, SplitGlassDividerColor(Runtime::Env<AppearanceKey>())).Frame({.width = InspectorDividerWidth}), Runtime::Alignment::Leading())
                                  .Background(GlassBackground(Material::Recipe::GlassVariant::Inspector, 0, 0.0))
                                  .Transition(Runtime::Transition::Move(Runtime::Edge::Trailing))
                                  .Id("inspector"));
        return Runtime::HStack({.alignment = Runtime::VerticalAlignment::Center, .spacing = 0.0}, std::move(columns))
            .Clipped()
            .Animation(Runtime::Animation::EaseInOut(InspectorDuration), shows);
    }
};

} // namespace

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@re D SwiftUI View.inspector(isPresented:content:)
Element Element::Inspector(Binding<bool> shown, Element content, double width) && {
    return Components::InspectorView{std::move(*this), std::move(content), std::move(shown), width};
}

} // namespace Glassier::Runtime
