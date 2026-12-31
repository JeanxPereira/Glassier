#pragma once

#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

// A window's tabs, NSTabBar's under Solarium (26B131): a bar under the toolbar, a tab for each of what the window has open, as wide as the
// others until they would be under 120, then scrolled. Notes: AppKit\WindowTabs26B131.md.
//
//     Element(Page(*open)).WindowTabs(tabs, open, {.close = ..., .add = ..., .move = ..., .detach = ...})
//
// On macOS each tab is a window of its own; here the program shows what is chosen, and opens a window for a tab that is taken out.
// Open seams: TabStacking (tabs that do not fit scroll, they do not pile up at the ends), TabWindowCentre (the tabs are laid out about the
// bar's middle, not the window's), TabDetachMorph (a tab taken out goes when it is let go of, with no picture that turns into the window),
// TabMerge (a tab is not dropped on another window's bar), TabPinned, TabOverview, TabInversion (the selected tab's content's matrix),
// TabSpringLoading, TabMiddleClick, TabPressed (no look of a press but the close button's is read).
namespace Glassier::Components {

struct WindowTab {
    std::string id, title;
    bool operator==(const WindowTab&) const = default;
};

// What the person may do with the tabs; what is not given is not offered.
struct WindowTabOptions {
    std::function<void(const std::string& id)> close = {};
    std::function<void()> add = {};                                               // the button after the tabs
    std::function<void(const std::string& id, std::size_t to)> move = {};         // to its place among the others
    std::function<void(const std::string& id)> detach = {};                       // to a window of its own
    bool always = false;                                                          // with a single tab too (Show Tab Bar)
};

// The places of `count` tabs across a room (NSTabBar's), a point between two: the width left over goes to the first ones, or, about the
// middle, to each side's. Under 120 each they are 120 and longer than the room together.
struct TabPlace {
    double x = 0.0, width = 0.0;
    bool operator==(const TabPlace&) const = default;
};
std::vector<TabPlace> PlaceTabs(std::size_t count, double room);

// The place among `places` a tab dragged to `x` has: the one whose middle is nearest its own.
std::size_t TabSlotAt(const std::vector<TabPlace>& places, double x, double width);

} // namespace Glassier::Components
