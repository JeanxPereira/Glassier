#pragma once

#include <Glassier/Components/NavigationStack.h>
#include <Glassier/Components/SplitView.h>
#include <Glassier/Components/WindowToolbar.h>
#include <Glassier/Runtime/View.h>

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

// SwiftUI's NavigationSplitView: a sidebar on its glass, a list between them if there is one, a detail and an inspector, and the window's unified
// toolbar over them all. It is the whole of its window, and is a description alone: each column is a tree of its own in the window, as SwiftUI
// gives each an NSHostingController of an NSSplitViewController (Notes\AppKit\SplitView26B131.md, section 6), and the window draws them
// (GlassierApp/ViewWindow.h does it for one that is its root). What the columns show changes with the states of the view that describes this one.
//
// A column's content is laid out under the toolbar; a ScrollContainer that begins right there goes on behind it, and so does the SidebarList.
//
// The window's title is the list's NavigationTitle where there is a list, else the detail's (SwiftUI\SplitToolbar26B131.md); the items of a column's
// WindowToolbar stand over it.
//
// Open seams: ToolbarSpacers (which items SwiftUI pushes to the end of their column's part: here all but the navigational ones), ToolbarInspectorAway
// (the items of an inspector that is away: here they are away too).
namespace Glassier::Components {

// navigationSplitViewColumnWidth(min:ideal:max:) and inspectorColumnWidth(min:ideal:max:): without a minimum the behavior's, without a maximum
// none; one width is all three.
struct SplitWidth {
    std::optional<double> minimum = {}, ideal = {}, maximum = {};
};

struct NavigationSplitView {
    std::optional<Runtime::Element> sidebar = {};
    std::optional<Runtime::Element> content = {};   // the column between: what a sidebar's item holds, for the detail to show one of
    Runtime::Element detail;
    std::optional<Runtime::Element> inspector = {};   // inspector(isPresented:): 270 points on the trailing side
    std::string title = {};   // for columns without a NavigationTitle of their own
    // The toolbar's items (ToolbarSymbolItem): those before the title, and those at its trailing end. That SwiftUI puts a flexible space
    // between the title and the second is an inference.
    std::vector<WindowToolbarItem> navigation = {}, actions = {};
    SplitWidth sidebarWidth = {}, contentWidth = {}, inspectorWidth = {};
    std::optional<double> detailMinimum = {};
    // columnVisibility and isPresented: whether the column shows; written when the person hides it or brings it back. None: the window's own.
    std::optional<Runtime::Binding<bool>> sidebarShown = {}, inspectorShown = {};
    Runtime::Element body() const;
};

// What the window is told: the columns' contents from the leading one, ready to be the roots of their trees.
struct NavigationPane {
    SplitColumn column;
    Runtime::Element root;
    std::optional<Runtime::Binding<bool>> shown = {};
};
struct NavigationSplit {
    std::vector<NavigationPane> panes;
    std::string title;
    std::vector<WindowToolbarItem> navigation, actions;
    // The first pane of a behavior; the count without one.
    std::size_t Find(SplitBehavior behavior) const;
    std::vector<SplitColumn> Columns() const;
};
inline constexpr const char* NavigationSplitKind = "NavigationSplit";
// The split view in a draw list; null without one. Another description is another object.
std::shared_ptr<const NavigationSplit> NavigationSplitOf(const Runtime::DrawList& list);

// A content below a bar `under` high that it may scroll behind, in the middle of the rest or at another place; under a split view, in the environment
// around that. The view stays the same one when the height changes.
Runtime::Element UnderToolbar(Runtime::Element content, double under, Runtime::Alignment alignment = Runtime::Alignment::Center(), std::optional<Runtime::EnvironmentValues> around = std::nullopt);

// Where the toolbar stands over the columns.
struct SplitToolbarPlaces {
    double leading = 0.0;     // what the window's buttons take
    double sidebar = 0.0;     // the sidebar's trailing edge
    double list = 0.0;        // the list's, for the line after it
    double inspector = 0.0;   // the inspector's leading edge
    bool inspectorShown = false;
    bool operator==(const SplitToolbarPlaces&) const = default;
};
// The toolbar over the columns: the sidebar's items with its button at the trailing end; what goes back and the navigational items, the title and the
// list's items; the detail's; the inspector's. `bars` is what each pane says of it.
std::vector<WindowToolbarItem> NavigationSplitToolbarItems(const NavigationSplit& split, std::span<const NavigationBar> bars, std::function<void()> toggle, const SplitToolbarPlaces& places);
Runtime::Element NavigationSplitToolbar(const NavigationSplit& split, std::span<const NavigationBar> bars, std::function<void()> toggle, const SplitToolbarPlaces& places);

} // namespace Glassier::Components
