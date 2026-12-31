#pragma once

#include <Glassier/Runtime/View.h>

#include <functional>
#include <string>

// SwiftUI's Link and HelpLink on macOS 27.2.1 (26B131; Notes\SwiftUI\LinkHelpBadge26B131.md).
//
// Open seams: LinkPressed (what a borderless NSButton does to its text while it is pressed; here the plain button's dimming), HelpFill (the fill
// of the help button's circle; here the push button's).
namespace Glassier::Components {

// Link(_:destination:): a text in the link's colour that opens an address (OpenURLAction, WindowActions.h), or runs an action.
Runtime::Element Link(std::string title, std::string address);
Runtime::Element Link(std::string title, std::function<void()> action);

// HelpLink: the round button with a question mark, which opens the help about what is beside it.
struct HelpLinkView {
    std::function<void()> action;
    std::string address = {};   // what is opened where there is no action
    Runtime::State<bool> highlighted = false;
    Runtime::Element body() const;
};
Runtime::Element HelpLink(std::string address);
Runtime::Element HelpLink(std::function<void()> action);

} // namespace Glassier::Components
