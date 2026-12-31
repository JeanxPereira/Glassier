#pragma once

#include <Glassier/Components/WindowToolbar.h>
#include <Glassier/Runtime/View.h>

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

// toolbar(id:content:) with customizationBehavior: a toolbar whose items the person chooses. A press of the other button on an item has a menu with
// Remove Item and Customize Toolbar…, which opens a sheet with every item there may be: from it they are dragged into the toolbar, within it to another
// place, and out of it to be removed. With Control held an item is dragged without the sheet. Notes: AppKit\TitlebarAccessory26B131.md.
//
// Open seams: ToolbarGapMotion (the items take their places at once around the gap, whose time is not read), ToolbarPaletteLook (the gaps between the
// sheet's parts and how much an item already in the toolbar is dimmed are not read: it is drawn as in a window that is not active),
// ToolbarSwayOffset (AppKit starts each item's movement a little into it), ToolbarEmptyMenu (a press of the other button on the toolbar beside its
// items is the system's), ToolbarFixedSpace (NSToolbarSpaceItem), ToolbarDragFade (the picture under the pointer is not half transparent). On Linux an
// item let go beyond the window goes back to its place: the compositor does not tell that from a drag given up.
namespace Glassier::Components {

struct ToolbarCustomization {
    std::vector<WindowToolbarItem> allowed;                      // toolbarAllowedItemIdentifiers: each with an id (WindowToolbarItem::Id)
    std::vector<std::string> standard;                           // toolbarDefaultItemIdentifiers
    Runtime::Binding<std::vector<std::string>> shown;            // the ids in the toolbar, in their order; the program keeps them
    std::optional<Runtime::Binding<bool>> customizing = {};      // whether the sheet is open; without one the toolbar keeps it
};

// Where an item of a customised toolbar is: its number in `shown` and its middle.
struct ToolbarSlot {
    std::size_t slot = 0;
    double middle = 0.0;
};
// The number an item let go at `x` takes: that of the first item whose middle is past it, or one more than the last's.
std::size_t ToolbarSlotAt(std::span<const ToolbarSlot> slots, double x);
// `shown` with the item at `from` moved before the one at `to`.
std::vector<std::string> ToolbarMoved(std::vector<std::string> shown, std::size_t from, std::size_t to);

} // namespace Glassier::Components
