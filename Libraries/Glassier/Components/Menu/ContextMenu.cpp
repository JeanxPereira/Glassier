#include <Glassier/Components/Menu.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace Glassier::Components {

namespace {

// The view with its menu's press, which asks the window's presenter: a view of its own, as that is in the environment.
struct WithContextMenu {
    Runtime::Element content;
    std::function<std::vector<MenuItem>(Point, Size)> items;
    // The menu is where the pointer is, and no highlight is drawn on the view.
    //@re D SwiftUI ContextMenuResponder.makePlatformContextMenu()
    Runtime::Element body() const {
        Runtime::Responder responder;
        responder.secondary = [items = items, tint = Runtime::Env<Runtime::TintKey>(), present = Runtime::Env<MenuPresenterKey>(), rightToLeft = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft](Point at, Point in, Size size) {
            if (!present) return;
            MenuRequest request;
            request.items = items(in, size);
            if (request.items.empty()) return;
            request.at = at, request.rightToLeft = rightToLeft, request.tint = tint;
            (*present)(std::move(request));
        };
        return Runtime::Element(content).Responds(std::move(responder));
    }
};

} // namespace

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@re D SwiftUI View.contextMenu(menuItems:)
Element Element::ContextMenu(std::vector<Components::MenuItem> items) && {
    return std::move(*this).ContextMenu([items = std::move(items)] { return items; });
}
//@own: the items made each time it opens
Element Element::ContextMenu(std::function<std::vector<Components::MenuItem>()> items) && {
    return std::move(*this).ContextMenu([items = std::move(items)](Point, Size) { return items(); });
}
//@own: the items of a place in the view
Element Element::ContextMenu(std::function<std::vector<Components::MenuItem>(Point, Size)> items) && {
    const Element own = *this;
    return Element(Components::WithContextMenu{std::move(*this), std::move(items)}).Carrying(own);
}

} // namespace Glassier::Runtime
