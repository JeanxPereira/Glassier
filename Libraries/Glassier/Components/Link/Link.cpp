#include <Glassier/Components/Link.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/PlainButton.h>
#include <Glassier/Components/PressInput.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/WindowActions.h>
#include <Glassier/Platform/OpenAddress.h>
#include <Glassier/Symbol/Name.h>
#include <GlassierWords/Strings.h>

#include <cstdio>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

struct LinkView {
    std::string title;
    std::function<void()> action;
    std::string address = {};   // what is opened where there is no action
    //@re D SwiftUI sub_19AAF01CC
    Runtime::Element body() const {
        const Appearance appearance = Runtime::Env<AppearanceKey>();
        const auto art = Runtime::Env<ControlArtKey>();
        const Color color = Runtime::Env<Runtime::TintKey>().value_or(art ? art->SystemColor("linkColor", appearance).value_or(AccentColor(appearance)) : AccentColor(appearance));
        return PlainButton(Text(std::vector<TextRun>{{.text = title, .color = color}}), action ? action : [open = Runtime::Env<OpenURLKey>(), address = address] { open(address); }).AccessibilityAddTraits(Runtime::AccessibilityTraits::IsLink);
    }
};

// The help button's side by its size class.
//@re D DesignLibrary sub_195DDEC68
double HelpSide(ControlSize size) {
    switch (size) {
    case ControlSize::Mini: return 16.0;
    case ControlSize::Small: return 20.0;
    case ControlSize::Large: return 28.0;
    case ControlSize::ExtraLarge: return 36.0;
    default: return 24.0;
    }
}

//@own: a button told by what it is for
void DescribeHelp(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    node.role = Runtime::AccessibilityRole::Button, node.label = "Help"_localized;
    node.press = Runtime::AccessibilityPress(item);
}

} // namespace

//@re D SwiftUICore OpenURLAction.callAsFunction(_:)
void OpenURLAction::operator()(const std::string& address) const {
    if (handler && *handler && (*handler)(address)) return;
    std::string error;
    if (!Platform::OpenAddress(address, &error)) std::fprintf(stderr, "Glassier: %s was not opened: %s\n", address.c_str(), error.c_str());
}

//@own: a link to an address
Runtime::Element Link(std::string title, std::string address) { return LinkView{std::move(title), {}, std::move(address)}; }
//@own: a link that does something of the program's
Runtime::Element Link(std::string title, std::function<void()> action) { return LinkView{std::move(title), std::move(action)}; }

//@re D DesignLibrary sub_195DDE82C
Runtime::Element HelpLinkView::body() const {
    const bool enabled = Runtime::Env<IsEnabledKey>(), active = Runtime::Env<AppearsActiveKey>();
    const Appearance appearance = Runtime::Env<AppearanceKey>();
    const ControlSize size = Runtime::Env<ControlSizeKey>();
    const InteractionState state = !enabled ? InteractionState::Disabled : *highlighted ? InteractionState::Pressed : InteractionState::Idle;
    const double side = HelpSide(size);
    Runtime::LeafOptions leaf;
    leaf.kind = DrawnKind;
    leaf.sizing = [side](const Runtime::ProposedSize&) { return Size{side, side}; };
    leaf.payload = std::make_shared<const DrawnLeaf>(DrawnLeaf{[=](const Runtime::DrawItem& item, Point origin, std::optional<double>, double, std::vector<ControlOverlay>& parts) {
        const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        AppendControlFill(parts, frame, side * 0.5, PushButtonFillKind(TintProminence::None, active), state, false, appearance);
        ControlOverlay mark;
        mark.frame = frame, mark.symbol = "questionmark"_symbol, mark.pointSize = size == ControlSize::Mini ? 11.0 : 13.0;
        mark.color = HierarchicalColor(HierarchicalLevel::Secondary, appearance);
        if (!enabled) mark.color.a *= 0.5f;
        parts.push_back(std::move(mark));
        return false;
    }});
    const std::function<void()> press = action ? action : [open = Runtime::Env<OpenURLKey>(), address = address] { open(address); };
    leaf.input = std::make_shared<PressInput>(highlighted, press, enabled, Runtime::InputHandler::FocusShape{{}, side * 0.5});
    leaf.describe = DescribeHelp;
    return Runtime::Leaf(std::move(leaf));
}

//@own: a page of help
Runtime::Element HelpLink(std::string address) { return HelpLinkView{{}, std::move(address)}; }
//@own: the program's own help
Runtime::Element HelpLink(std::function<void()> action) { return HelpLinkView{std::move(action)}; }

} // namespace Glassier::Components
