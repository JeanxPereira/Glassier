#pragma once

#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// A SwiftUI List with SidebarListStyle on macOS under Solarium, as an NSTableView source list hosting SwiftUI cells: the table's
// style data (paddings, column insets, the selection's inset and radius), the cell's frame (CellContentModifier) and the row's
// label (SidebarRow_Mac), all by the sidebar row size. Notes: Settings\SettingsWindow26B131.md sections 3, 11.3, 26, 27.1, 37.
namespace Glassier::Components {

// NSTableViewRowSizeStyle as the sidebar reads it (NSTableViewCurrentRowSizeStyle): small 1, medium 2, large 3.
enum class SidebarRowSize : int { Small = 1, Medium = 2, Large = 3 };

// One row of _NSSidebarMetricsForRowSize_isSolariumEnabled's tables, 14 doubles: [0] the font's point size, [1] the image width,
// [2] the image-to-text gap plus 2, [8] the row height; the rest as AppKit's consumers read them (section 3).
using SidebarMetricsRow = std::array<double, 14>;
SidebarMetricsRow SidebarMetrics(SidebarRowSize size, bool solarium);

// A row's selection: emphasized (the accent fill) when the list is first responder in the key window, unemphasized (the glass's vibrant matrix
// of a label level) otherwise, none when the row is not selected.
enum class SidebarSelection { None, Unemphasized, Emphasized };
struct SidebarRowLook {
    SidebarSelection selection = SidebarSelection::None;
    Color title;
};
SidebarRowLook SidebarRowLookOf(bool selected, bool focused, bool active, Appearance appearance);

// A label row: its identity, its title and its icon.
struct SidebarRow {
    std::string id;
    std::string title;
    Runtime::Element icon;
    std::string symbol = {};   // drawn as the icon in its place: in the accent, in the title's colour while the selection is emphasized
    std::string badge = {};    // at the row's end (Badge.h)
    bool header = false;       // a section's header (a group row): its title alone, and no press
};

// Whether the views are the sidebar's of a window's split view, told by what shows the column. A source list has no padding over its first row there.
struct SidebarColumnKey {
    using Value = bool;
    static Value DefaultValue() { return false; }
};

// The list, as high as its rows, each answering to its id in the layout's frames. A press on a row tells `select`.
struct SidebarListView {
    std::vector<SidebarRow> rows;
    std::optional<std::string> selection;
    bool focused = false;   // the table is first responder
    std::function<void(const std::string&)> select;
    SidebarRowSize size = SidebarRowSize::Medium;
    // What takes a row's press in place of `select`, for a list with the keys.
    std::function<std::shared_ptr<Runtime::InputHandler>(const std::string& id)> input = {};
    // Where a row is in the list, from its top: y and height; `column` as SidebarColumnKey has it.
    std::optional<std::pair<double, double>> Span(const std::string& id, bool column = false) const;
    Runtime::Element body() const;
};

// .searchable(placement: .sidebar): `list`, which scrolls, under a bar with the search field, which stays at the column's top.
Runtime::Element SidebarSearchable(Runtime::Element list, Runtime::Element field);

// List(selection:) { Section(title) { Label(title, systemImage:) } } in a sidebar: it scrolls, the row chosen is the binding's, and while it has the
// focus, which a press gives it, the selection is emphasized and Up and Down move it, the row they choose scrolled into view.
struct SidebarItem {
    std::string id;
    std::string title;
    std::string symbol;
    std::string badge = {};   // badge(_:): how many there are of what the row leads to
};
struct SidebarSection {
    std::string title = {};   // no header without one
    std::vector<SidebarItem> items;
};
struct SidebarListOptions {
    // .searchable(placement: .sidebar): the field over the list, which scrolls under it. What the list shows for its text is the owner's.
    std::optional<Runtime::Binding<std::string>> search = {};
    std::string prompt = "Search";
    SidebarRowSize size = SidebarRowSize::Medium;
};
Runtime::Element SidebarList(std::vector<SidebarSection> sections, Runtime::Binding<std::string> selection, SidebarListOptions options = {});

} // namespace Glassier::Components
