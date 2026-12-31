// Addresses are SwiftUI's.
#include <Glassier/Components/DisclosureGroup.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/PressInput.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/TableView.h>
#include <Glassier/Components/Text.h>

#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

// The widget's art is 13 points square at every control size.
constexpr double kTriangle = 13.0;
// The row's spacing, and that of a mini one (0x19ac54e24); its padding above and below (0x19aa27a74).
constexpr double kSpacing = 4.0, kMiniSpacing = 1.0, kRowPadding = 4.0;

struct DisclosureTriangle {
    Runtime::Binding<bool> expanded;
    Runtime::State<bool> pressed = false;
    // The first frame of the art for each direction: it does not turn.
    //@re D SwiftUI DisclosureTriangleWidgetDefinition.coreUIOptions
    Runtime::Element body() const {
        const bool open = *expanded, enabled = Runtime::Env<IsEnabledKey>();
        const Appearance appearance = Runtime::Env<AppearanceKey>();
        ControlOverlay look;
        if (const auto art = Runtime::Env<ControlArtKey>())
            if (const auto table = art->Table(appearance)) {
                const bool right = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft;
                look.picture = open ? table->triangleDown : right ? table->triangleLeft : table->triangleRight;
                look.pictureKey = open ? "tableTriangleDown" : right ? "tableTriangleLeft" : "tableTriangleRight";
            }
        look.multiply = HierarchicalColor(HierarchicalLevel::Primary, appearance);
        if (!enabled) look.opacity = 0.5;
        const auto toggle = [expanded = expanded] { Runtime::WithAnimation(Runtime::Animation::Default(), [&] { expanded.Set(!expanded.Get()); }); };
        return Picture(std::move(look))
            .Overlay(Area(std::make_shared<PressInput>(pressed, toggle, enabled, Runtime::InputHandler::FocusShape{})))
            .Frame({.width = kTriangle, .height = kTriangle})
            .Accessibility({.role = Runtime::AccessibilityRole::DisclosureTriangle, .enabled = enabled, .expanded = open, .expand = [toggle, open](bool opens) {
                if (opens != open) toggle();
            }});
    }
};

} // namespace

// VStack(spacing: 0) { the row; VStack { the content } while it is open }.
//@re D SwiftUI LeadingAlignedDisclosureGroupStyle.makeBody(configuration:)
Runtime::Element DisclosureGroupView::body() const {
    using namespace Runtime;
    const Binding<bool> open = expanded ? *expanded : Binding<bool>(own);
    const bool enabled = Env<IsEnabledKey>(), mini = Env<ControlSizeKey>() == ControlSize::Mini;
    // The label is told it is enabled: a Text would halve itself again.
    std::vector<Element> parts;
    parts.push_back(HStack({VerticalAlignment::Center, mini ? kMiniSpacing : kSpacing}, Element(DisclosureTriangle{open}),
                           Element(label).Environment<IsEnabledKey>(true).Opacity(enabled ? 1.0 : 0.5), Spacer())
                        .Padding(EdgeSet::Top | EdgeSet::Bottom, kRowPadding)
                        .Accessibility({.named = true}));
    if (*open) parts.push_back(VStack({}, std::vector<Element>(content)).FixedSize(true, true).Transition(Runtime::Transition::VerticalDisclosure()));
    return VStack({HorizontalAlignment::Center, 0.0}, std::move(parts));
}

//@own: the view's parts
Runtime::Element DisclosureGroup(Runtime::Element label, Runtime::Binding<bool> expanded, std::vector<Runtime::Element> content) {
    return DisclosureGroupView{std::move(label), std::move(content), std::move(expanded)};
}
//@re D SwiftUI DisclosureGroup<>.init(_:isExpanded:content:)
Runtime::Element DisclosureGroup(std::string title, Runtime::Binding<bool> expanded, std::vector<Runtime::Element> content) {
    return DisclosureGroup(Text(std::move(title)), std::move(expanded), std::move(content));
}
//@re D SwiftUI DisclosureGroup<>.init(_:content:)
Runtime::Element DisclosureGroup(std::string title, std::vector<Runtime::Element> content) { return DisclosureGroupView{Text(std::move(title)), std::move(content)}; }

} // namespace Glassier::Components
