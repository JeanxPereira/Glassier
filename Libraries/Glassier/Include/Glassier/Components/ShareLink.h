#pragma once

#include <Glassier/Components/Menu.h>
#include <Glassier/Platform/ShareSheet.h>
#include <Glassier/Runtime/View.h>

#include <string>
#include <vector>

// SwiftUI's ShareLink: a button whose menu has a row for each thing that may be done with what is shared, as the menu of AppKit's sharing picker has one for
// each service (Notes\AppKit\ImageWellRuler26B131.md). The services are the system's here: its clipboard, its mail program and its own sheet of the rest.
//
// Open seams: SharePopover (the picker that is a popover, with the people and the programs it offers, is ShareKit's).
namespace Glassier::Components {

using Platform::SharedItems;

// The rows, for a menu of a program's own (a toolbar's, one beside a file): `services` are the program's, after the system's. For a view's body, whose
// clipboard they take.
std::vector<MenuItem> ShareMenu(SharedItems items, std::vector<MenuItem> services = {});

// ShareLink(item:subject:message:) and ShareLink(_:item:): "Share…" with its symbol, or a title of its own.
Runtime::Element ShareLink(SharedItems items, std::vector<MenuItem> services = {});
Runtime::Element ShareLink(std::string title, SharedItems items, std::vector<MenuItem> services = {});

} // namespace Glassier::Components
