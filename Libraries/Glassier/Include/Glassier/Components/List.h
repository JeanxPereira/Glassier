#pragma once

#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

// SwiftUI's List in a window's content: an outline view of one column whose rows are views, on macOS 27.2.1 (26B131). The sidebar's is
// SidebarList. Notes: SwiftUI\List26B131.md, AppKit\TableOutline26B131.md.
namespace Glassier::Components {

// Inset is the automatic one: rows of 28 at the least, the selection rounded and 10 from the sides. Plain and Bordered are as wide as the list,
// rows of 24 at the least; Bordered has a line around it.
// On an iPhone (Idiom.h) the automatic one is InsetGrouped: each section on a rounded box of its own. Grouped has the boxes as wide as the list, and the
// others are Plain, whose headers stay while their rows show. On a Mac the two grouped ones are the automatic one.
enum class ListStyle : std::uint8_t { Automatic, Inset, Plain, Bordered, InsetGrouped, Grouped };

// HorizontalAlignment.listRowSeparatorLeading: where the line under a row begins on an iPhone, the row's content unless a view in it says so.
Runtime::HorizontalAlignment ListRowSeparatorLeading();

struct ListOptions {
    // The ids of the rows selected; without one a row is not selected. An id with no row stays until the selection changes.
    std::optional<Runtime::Binding<std::set<std::string>>> selection = {};
    bool allowsMultipleSelection = true;
    std::function<bool(const std::string& id)> selectable = {};   // none: every row
    std::function<void(const std::string& id)> activate = {};     // a double click on a row (contextMenu's primaryAction)
    std::function<void(const std::set<std::string>& ids)> remove = {};   // Delete, over the rows selected (onDelete)
    ListStyle style = ListStyle::Automatic;
    bool alternatingRows = false;           // alternatingRowBackgrounds(): every other row on a darker ground, and no lines
    // The ids of the rows of an outline that are open; without one the list keeps them, closed at first.
    std::optional<Runtime::Binding<std::set<std::string>>> expanded = {};
    bool background = true;                 // scrollContentBackground(_:): false for a list over what is behind it, as in a sidebar
    std::optional<double> minRowHeight = {};   // environment(\.defaultMinListRowHeight)
    // What a row is found by when its first letters are typed; none: typing is not taken (SwiftUI looks for the row's texts itself).
    std::function<std::string(const std::string& id)> text = {};
    // On an iPhone alone. While it is edited a row has a circle to choose it by where several may be selected, else a button that deletes it where
    // `remove` is given, and a handle to move it by where its ForEach has OnMove.
    bool editing = false;
    // What stands for a section in the letters at the list's edge (sectionIndexLabel), which a finger goes along; none for an empty text.
    std::function<std::string(std::size_t section)> indexLabel = {};
};

// List(selection:) { Section { ForEach } }: a section for each group of rows, a header above it that stays while its rows show. It has only the
// rows that show, scrolls them, and takes the keys of a Table. The rows of a section without ids are known by their number in the list, from "0".
//     List({ForEach(names, id, row).Section(Text("Names"))}, {.selection = chosen})
// The rows of a ForEach with OnMove are dragged to another place of their section (Notes: AppKit\TableReorder26B131.md).
// Open seams: ListHeaderStyle (a header's own font and what is behind one that floats: here the list's background), ListRowMotion (rows that
// come and go have the time and the curve of the program's animation, where a table has 0.2 s and ease out), ListSeparatorGuide (a line starts at
// the row's content, not at its first text), ListStripesBelow (no stripes under the last row), ListRowTraitsThrough (a row whose own body gives the
// modifiers above is not asked), ListMoveColor (the line of a drag of rows is in the accent).
Runtime::Element List(std::vector<Runtime::LazySection> sections, ListOptions options = {});
// A row of a list that opens in levels, and the rows under it.
struct OutlineItem {
    std::string id;
    std::function<Runtime::Element()> row;
    std::function<std::vector<OutlineItem>()> children = {};   // none for a row that does not open; asked for while it is open
    bool triangle = true;                                      // false for a row that is open for good, with nothing to close it by
};
// List(_:children:selection:rowContent:): a triangle before each row that opens, which shows its children one level in. With Option held it
// opens those inside too. Right and Left open and close the rows selected, and Left on one that is closed goes to the row it is in.
//     List(OutlineItems(folders, id, children, row), {.selection = chosen})
Runtime::Element List(std::vector<OutlineItem> items, ListOptions options = {});
// The items of values that hold others of their own type: `children(value)` is a pointer to them, null for a value that has none.
template <class T, class Id, class Children, class Row>
std::vector<OutlineItem> OutlineItems(const std::vector<T>& values, Id id, Children children, Row row) {
    std::vector<OutlineItem> items;
    for (const T& value : values) {
        const auto kept = std::make_shared<const T>(value);
        OutlineItem item{id(*kept), [kept, row] { return Runtime::Element(row(*kept)); }};
        if (children(*kept) != nullptr) item.children = [kept, id, children, row] { return OutlineItems(*children(*kept), id, children, row); };
        items.push_back(std::move(item));
    }
    return items;
}

// List(selection:) over one id at most, none where nothing is selected.
Runtime::Element List(std::vector<Runtime::LazySection> sections, Runtime::Binding<std::optional<std::string>> selection, ListOptions options = {});
Runtime::Element List(std::vector<OutlineItem> items, Runtime::Binding<std::optional<std::string>> selection, ListOptions options = {});

} // namespace Glassier::Components
