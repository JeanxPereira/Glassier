#include <Glassier/Components/Presentation.h>

#include <utility>

namespace Glassier::Components {

namespace {

// A leaf that draws nothing and says what the view presents. A view of its own, so that the environment is the one around the modifier.
struct Presents {
    Presentation what;
    //@own: the leaf, as large as what it is behind
    Runtime::Element body() const {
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
    presentation.alert.buttons = AlertButtonsOf(std::move(buttons), dialog);
    return Bound(std::move(view), std::move(presentation));
}

} // namespace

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

//@re D SwiftUI View.alert(_:isPresented:actions:message:)
Element Element::Alert(std::string title, Binding<bool> shown, std::vector<Components::AlertButton> buttons, std::string message) && {
    return Components::Asking(std::move(*this), std::move(title), std::move(shown), std::move(buttons), std::move(message), false);
}

//@re D SwiftUI View.confirmationDialog(_:isPresented:titleVisibility:actions:message:)
Element Element::ConfirmationDialog(std::string title, Binding<bool> shown, std::vector<Components::AlertButton> buttons, std::string message) && {
    return Components::Asking(std::move(*this), std::move(title), std::move(shown), std::move(buttons), std::move(message), true);
}

} // namespace Glassier::Runtime
