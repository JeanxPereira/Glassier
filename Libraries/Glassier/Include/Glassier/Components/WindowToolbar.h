#pragma once

#include <Glassier/Components/GlassEffect.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Runtime/Transfer.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Window/ToolbarLayout.h>

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// NSToolbar's unified toolbar as a view: its items in the toolbar's order, placed by AppKit's rules (Window::LayoutToolbar), the glass
// platters they share under them. Notes: Settings\SettingsWindow26B131.md sections 33, 36 and 38.
//
// The items a narrow toolbar has no room for go, the last first, into the menu of a button at its end (NSToolbarClippedItemsIndicator; Notes:
// AppKit\ToolbarOverflow26B131.md).
//
// Open seams: ToolbarOverflowMotion (how long the button takes to grow from a fifth of its size is not read: it is there at once),
// ToolbarMenuIndicator (the arrow beside a menu's symbol: it is hidden).
namespace Glassier::Components {

// What a toolbar whose items the person chooses (ToolbarCustomization.h) does with them, each by its number.
struct ToolbarEditing {
    bool open = false;   // the sheet is, and a press on an item takes it along
    std::function<Runtime::Transfer(std::size_t)> carries;
    std::function<std::vector<MenuItem>(std::size_t)> menu;
    std::function<bool(const Runtime::Transfer&)> accepts;
    std::function<Runtime::DropOperation(const Runtime::Transfer&, std::optional<std::size_t>)> over;   // before which item
    std::function<void()> left;
    std::function<bool(const Runtime::Transfer&, std::size_t)> dropped;
};

struct WindowToolbarItem {
    Window::ToolbarItemSpec spec;
    Runtime::Element content;
    std::optional<MenuItem> menu = {};   // menuFormRepresentation: what it is in the overflow's menu; none, or one that has neither a title nor an image, is not in it
    std::string id = {};                 // what a ToolbarCustomization calls it
    std::shared_ptr<const ToolbarEditing> editing = {};   // a ToolbarCustomization's, as the two below
    std::size_t slot = 0;
    bool gap = false;                    // room for the item that is dragged
    // The higher stays longer in a narrow toolbar; -1000 is low and 1000 high.
    WindowToolbarItem Priority(int priority) && {
        spec.priority = priority;
        return std::move(*this);
    }
    WindowToolbarItem Id(std::string name) && {
        id = std::move(name);
        return std::move(*this);
    }
};

// The tracking separator on the sidebar's divider: what follows is the detail's.
WindowToolbarItem ToolbarSidebarTracking();
// The one on another divider, which ends at `divider` in the toolbar.
WindowToolbarItem ToolbarTracking(double divider);
// The button that shows and hides the sidebar (NSToolbarToggleSidebarItem), a platter of its own, and the space before it: it stands at the
// sidebar's trailing end while that is open, after the window's buttons else (that order is
// not read in SwiftUI). Before ToolbarSidebarTracking.
WindowToolbarItem ToolbarFlexibleSpace();
WindowToolbarItem ToolbarToggleSidebar(std::function<void()> action);
// A button of a symbol alone, in the navigation group when `navigational`; disabled without an action; under the pointer and
// pressed it has a fill inside the platter. The label is its name for a screen reader and in the overflow's menu.
WindowToolbarItem ToolbarSymbolItem(std::string symbol, std::function<void()> action = {}, bool navigational = true, std::string label = {});
// One that opens a menu (NSMenuToolbarItem without its indicator).
WindowToolbarItem ToolbarMenuItem(std::string symbol, std::vector<MenuItem> items, bool navigational = false, std::string label = {});
// The window's title, inline.
WindowToolbarItem ToolbarTitle(std::string title);

// As wide as it is proposed, the unified toolbar's height; `sidebarDivider` is the sidebar's right edge in it.
struct WindowToolbarView {
    std::vector<WindowToolbarItem> items;
    double sidebarDivider = 0.0;
    double leadingSpace = 0.0;   // the window's buttons', for a toolbar with items before the separator
    Runtime::State<std::shared_ptr<std::map<int, GlassPress>>> presses = std::make_shared<std::map<int, GlassPress>>();   // by platter, what its glass keeps
    Runtime::Element body() const;

private:
    Runtime::Element Items(double width) const;
};

} // namespace Glassier::Components
