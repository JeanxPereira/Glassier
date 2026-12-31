#include <Glassier/Components/Badge.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>

#include <utility>
#include <vector>

namespace Glassier::Components {

// The text's medium at 10 in 4 and 2 points of padding, and at least 18 wide on a capsule. On a chosen row it is white with no capsule, in a window
// that is not active the third level, a prominent one on the fifth.
//@re D DesignLibrary sub_195DD8958
Runtime::Element BadgeView::body() const {
    const Appearance appearance = Runtime::Env<AppearanceKey>();
    const bool active = Runtime::Env<AppearsActiveKey>(), chosen = Runtime::Env<BackgroundProminenceKey>() == BackgroundProminence::Increased;
    constexpr Color White{1.0f, 1.0f, 1.0f, 1.0f};
    ControlOverlay look;
    look.text = text, look.pointSize = 10.0, look.medium = true;
    look.color = !active ? HierarchicalColor(HierarchicalLevel::Tertiary, appearance) : prominent || chosen ? White : HierarchicalColor(HierarchicalLevel::Secondary, appearance);
    Runtime::Element badge = TextLine(std::move(look)).Padding(Runtime::EdgeSet::Horizontal, 4.0).Padding(Runtime::EdgeSet::Vertical, 2.0);
    if (!prominent) return badge;
    badge = std::move(badge).Frame(Runtime::FlexFrameOptions{.minWidth = 18.0});
    if (active && chosen) return badge;
    const auto art = Runtime::Env<ControlArtKey>();
    const std::optional<Color> red = art ? art->SystemColor("systemRedColor", appearance) : std::nullopt;
    if (active && !red) return badge;
    return std::move(badge).Background(Shape(ShapeKind::Capsule, active ? *red : HierarchicalColor(HierarchicalLevel::Quinary, appearance)));
}

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@re D SwiftUI sub_19B8AF8D4
Element Element::Badge(std::string text, bool prominent) && {
    if (text.empty()) return std::move(*this);
    const Element row = *this;
    return HStack({.spacing = 0.0}, {std::move(*this), Spacer(8.0), Element(Components::BadgeView{std::move(text), prominent}).LayoutPriority(1.0)}).Carrying(row);
}

} // namespace Glassier::Runtime
