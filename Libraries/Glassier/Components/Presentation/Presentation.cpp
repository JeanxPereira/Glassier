#include <Glassier/Components/Presentation.h>

#include "Components/Phone/PhoneStage.h"

#include <utility>

namespace Glassier::Components {

namespace {

// A leaf that draws nothing and says what the view presents. A view of its own, so that the environment is the one around the modifier.
struct Presents {
    Presentation what;
    //@own: the leaf, as large as what it is behind
    Runtime::Element body() const {
        if (Runtime::Env<PhoneStageKey>() && what.kind != PresentationKind::Suggestions) return PhonePresents(what);
        Presentation presentation = what;
        presentation.environment = Runtime::Detail::CurrentEnvironment();
        Runtime::LeafOptions leaf;
        leaf.kind = PresentationKindName;
        leaf.sizing = [](const Runtime::ProposedSize& proposal) { return Size{proposal.width.value_or(0.0), proposal.height.value_or(0.0)}; };
        leaf.payload = std::make_shared<const Presentation>(std::move(presentation));
        return Runtime::Leaf(std::move(leaf));
    }
};

//@own: the view over what its binding says
Runtime::Element Bound(Runtime::Element view, Presentation presentation) {
    presentation.asked = presentation.shown.Get();
    return Presenting(std::move(view), std::move(presentation));
}

//@own: an alert or a confirmation dialog, which are one panel and differ in the buttons added to the program's
Runtime::Element Asking(Runtime::Element view, std::string title, Runtime::Binding<bool> shown, std::vector<AlertButton> buttons, std::string message, bool dialog) {
    Presentation presentation(PresentationKind::Alert, std::move(shown));
    presentation.alert.message = std::move(title), presentation.alert.informative = std::move(message);
    presentation.actions = buttons, presentation.dialog = dialog;
    presentation.alert.buttons = AlertButtonsOf(std::move(buttons), dialog);
    return Bound(std::move(view), std::move(presentation));
}

//@own: a modifier of a sheet's content, which goes up to the sheet
Runtime::Element Asks(Runtime::Element view, std::function<void(SheetOptions&)> change) { return std::move(view).TransformPreference<SheetOptionsKey>(std::move(change)); }

} // namespace

//@own: of two contents the first that says it
void SheetOptionsKey::Reduce(SheetOptions& value, const SheetOptions& next) {
    if (!value.detents) value.detents = next.detents, value.selected = next.selected, value.selection = next.selection;
    if (!value.grabber) value.grabber = next.grabber;
    if (!value.dismissDisabled) value.dismissDisabled = next.dismissDisabled;
    if (!value.interactiveThrough) value.interactiveThrough = next.interactiveThrough;
    if (!value.cornerRadius) value.cornerRadius = next.cornerRadius;
}

//@own: the binding is another at each description, and its value is what counts
bool SheetOptions::operator==(const SheetOptions& other) const {
    return detents == other.detents && selected == other.selected && grabber == other.grabber && dismissDisabled == other.dismissDisabled && interactiveThrough == other.interactiveThrough && cornerRadius == other.cornerRadius;
}

//@own: see the header
Runtime::Element Presenting(Runtime::Element view, Presentation presentation) { return std::move(view).Background(Presents{std::move(presentation)}); }

//@own: see the header
std::vector<PresentationAt> PresentationsOf(Runtime::DrawSpan list, Point origin) {
    std::vector<PresentationAt> out;
    for (const Runtime::DrawItem& item : list)
        // A view that is leaving takes what it presents with it.
        if (item.kind == PresentationKindName && item.payload != nullptr && !item.leaving)
            out.push_back({item.node, std::static_pointer_cast<const Presentation>(item.payload), {origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height}});
    return out;
}

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@re D SwiftUI View.popover(isPresented:attachmentAnchor:arrowEdge:content:)
Element Element::Popover(Binding<bool> shown, Element content, Edge arrow) && {
    Components::Presentation presentation(Components::PresentationKind::Popover, std::move(shown));
    presentation.content = std::move(content), presentation.arrow = arrow;
    return Components::Bound(std::move(*this), std::move(presentation));
}

//@re D SwiftUI View.sheet(isPresented:onDismiss:content:)
Element Element::Sheet(Binding<bool> shown, Element content, std::function<void()> dismissed) && {
    Components::Presentation presentation(Components::PresentationKind::Sheet, std::move(shown));
    presentation.content = std::move(content), presentation.dismissed = std::move(dismissed);
    return Components::Bound(std::move(*this), std::move(presentation));
}

//@re D SwiftUI View.fullScreenCover(isPresented:onDismiss:content:)
Element Element::FullScreenCover(Binding<bool> shown, Element content, std::function<void()> dismissed) && {
    Components::Presentation presentation(Components::PresentationKind::Cover, std::move(shown));
    presentation.content = std::move(content), presentation.dismissed = std::move(dismissed);
    return Components::Bound(std::move(*this), std::move(presentation));
}

//@re D SwiftUI View.presentationDetents(_:)
Element Element::PresentationDetents(std::vector<Components::PresentationDetent> detents) && {
    return Components::Asks(std::move(*this), [detents = std::move(detents)](Components::SheetOptions& options) { options.detents = detents, options.selected.reset(), options.selection = nullptr; });
}

//@re D SwiftUI View.presentationDetents(_:selection:)
Element Element::PresentationDetents(std::vector<Components::PresentationDetent> detents, Binding<Components::PresentationDetent> selection) && {
    return Components::Asks(std::move(*this), [detents = std::move(detents), now = selection.Get(), selected = std::make_shared<const Binding<Components::PresentationDetent>>(std::move(selection))](Components::SheetOptions& options) {
        options.detents = detents, options.selected = now, options.selection = selected;
    });
}

//@re D SwiftUI View.presentationDragIndicator(_:)
Element Element::PresentationDragIndicator(bool visible) && {
    return Components::Asks(std::move(*this), [visible](Components::SheetOptions& options) { options.grabber = visible; });
}

//@re D SwiftUI View.interactiveDismissDisabled(_:)
Element Element::InteractiveDismissDisabled(bool disabled) && {
    return Components::Asks(std::move(*this), [disabled](Components::SheetOptions& options) { options.dismissDisabled = disabled; });
}

//@re D SwiftUI View.presentationBackgroundInteraction(_:)
Element Element::PresentationBackgroundInteraction(Components::PresentationDetent upThrough) && {
    return Components::Asks(std::move(*this), [upThrough](Components::SheetOptions& options) { options.interactiveThrough = upThrough; });
}

//@re D SwiftUI View.presentationCornerRadius(_:)
Element Element::PresentationCornerRadius(double radius) && {
    return Components::Asks(std::move(*this), [radius](Components::SheetOptions& options) { options.cornerRadius = radius; });
}

//@re D SwiftUI View.alert(_:isPresented:actions:message:)
Element Element::Alert(std::string title, Binding<bool> shown, std::vector<Components::AlertButton> buttons, std::string message) && {
    return Components::Asking(std::move(*this), std::move(title), std::move(shown), std::move(buttons), std::move(message), false);
}

//@re D SwiftUI View.confirmationDialog(_:isPresented:titleVisibility:actions:message:)
Element Element::ConfirmationDialog(std::string title, Binding<bool> shown, std::vector<Components::AlertButton> buttons, std::string message) && {
    return Components::Asking(std::move(*this), std::move(title), std::move(shown), std::move(buttons), std::move(message), true);
}

} // namespace Glassier::Runtime
