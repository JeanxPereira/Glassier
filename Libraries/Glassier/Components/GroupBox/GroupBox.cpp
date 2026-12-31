// Addresses are SwiftUI's.
#include <Glassier/Components/GroupBox.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>

#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

// spacing(Spacing()) (0x19a96d14c): the group asks its neighbours for nothing of its label's.
class PlainSpacing final : public Runtime::LayoutSpec {
public:
    //@own: the child's
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override { return children[0]->SizeThatFits(proposal); }
    //@own: the child whole
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const>, const Runtime::LayoutContext&) const override { return {{bounds, proposal}}; }
    //@re D SwiftUI MacIdiomGroupBoxStyle.makeBody(configuration:)
    Runtime::Spacing GetSpacing(std::span<Runtime::LayoutChild* const>, const Runtime::LayoutContext&) const override { return Runtime::Spacing::Empty(); }
};

// The content 5 in from a plate of primary at 0.03 (DesignLibrary 0x195f89be4), corners continuous, and cut at it.
//@re D DesignLibrary MacGroupBox.body.getter
Runtime::Element Plate(std::vector<Runtime::Element> content) {
    ControlOverlay fill;
    fill.color = HierarchicalColor(HierarchicalLevel::Primary, Runtime::Env<AppearanceKey>());
    fill.opacity = 0.03, fill.cornerRadius = GroupBoxCorner, fill.continuous = true;
    return Runtime::VStack({}, std::move(content)).Padding(5.0).Background(Shape(ShapeKind::RoundedRectangle, std::move(fill))).Clipped(GroupBoxCorner);
}

} // namespace

//@re D SwiftUI MacIdiomGroupBoxStyle.makeBody(configuration:)
Runtime::Element GroupBoxView::body() const {
    std::vector<Runtime::Element> parts;
    if (label) parts.push_back(Runtime::Element(*label).Padding(Runtime::EdgeInsets{0.0, 10.0, 0.0, 0.0}));
    parts.push_back(Plate(content));
    std::vector<Runtime::Element> group = {Runtime::VStack({Runtime::HorizontalAlignment::Leading, 3.0}, std::move(parts))};
    return Runtime::CustomLayout(std::make_shared<PlainSpacing>(), std::move(group)).AccessibilityElement(Runtime::AccessibilityChildren::Contain);
}

//@own: see the header
Runtime::Element GroupBox(Runtime::Element label, std::vector<Runtime::Element> content) { return GroupBoxView{std::move(label), std::move(content)}; }
// .subheadline (0x19a96c7c8), 11 points.
//@re D SwiftUI GroupBox<>.init(_:content:)
Runtime::Element GroupBox(std::string title, std::vector<Runtime::Element> content) { return GroupBoxView{Text(std::move(title), 11.0), std::move(content)}; }
//@own: see the header
Runtime::Element GroupBox(std::vector<Runtime::Element> content) { return GroupBoxView{std::nullopt, std::move(content)}; }

} // namespace Glassier::Components
