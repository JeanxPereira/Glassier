#pragma once

#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <vector>

// A grid of items that are selected, as NSCollectionView has them on macOS 27.2.1 (26B131): by a press, by a rectangle drawn around them and by the
// arrows, and dragged to another place. Notes: AppKit\CollectionView26B131.md.
namespace Glassier::Components {

// What a press or a rectangle that is not over yet will do to the item, or that a drag is over it.
enum class CollectionHighlight : std::uint8_t { None, ForSelection, ForDeselection, AsDropTarget };
struct CollectionItemState {
    bool selected = false;
    CollectionHighlight highlight = CollectionHighlight::None;
    bool focused = false;   // the grid has the keys, in the window that has them
    // As it is to look: selected, or about to be.
    bool Chosen() const { return highlight == CollectionHighlight::ForSelection || (selected && highlight != CollectionHighlight::ForDeselection); }
    bool operator==(const CollectionItemState&) const = default;
};

// Items under a header and over a footer, both as wide as the grid. The ids are different in all of the sections.
struct CollectionSection {
    std::vector<std::string> ids;
    std::optional<Runtime::Element> header = {}, footer = {};
    double headerHeight = 0.0, footerHeight = 0.0;
};

struct CollectionGridOptions {
    Size itemSize{100.0, 100.0};
    double spacing = 10.0, lineSpacing = 10.0;   // the least between two of a line, and between two lines
    Runtime::EdgeInsets margins{10.0, 10.0, 10.0, 10.0};   // around the lines of each section
    bool pinsHeaders = false, pinsFooters = false;         // they stay in sight while their section shows
    // The ids of the items selected; without one an item is not selected. An id with no item stays until the selection changes.
    std::optional<Runtime::Binding<std::set<std::string>>> selection = {};
    bool allowsMultipleSelection = true;
    bool allowsEmptySelection = true;                                    // a press between the items deselects them
    std::function<bool(const std::string& id)> selectable = {};          // none: every item
    std::function<void(const std::string& id)> activate = {};            // a double click on an item
    std::function<void(const std::set<std::string>& ids)> remove = {};   // Delete, over the items selected
    // The items are dragged: `from` has their numbers in order, and `to` is the number of the item they are let go before, as they all were (Move).
    std::function<void(const std::vector<std::size_t>& from, std::size_t to)> move = {};
    // The same for a grid of several sections: `to` is the number of an item in the section, as they all were.
    std::function<void(const std::vector<std::string>& ids, std::size_t section, std::size_t to)> regroup = {};
};

// As many items to a line as fit, in a scroll view of its own; what is left over goes between them, and the last line's stand under the others'. `item` draws one by its state, all of it: the grid adds nothing to an item that is
// selected. Only the items that show are asked for.
//     CollectionGrid(ids, [](const std::string& id, const CollectionItemState& state) { return Photo(id, state.Chosen()); }, {.selection = chosen})
Runtime::Element CollectionGrid(std::vector<std::string> ids, std::function<Runtime::Element(const std::string& id, const CollectionItemState& state)> item, CollectionGridOptions options = {});
Runtime::Element CollectionGrid(std::vector<CollectionSection> sections, std::function<Runtime::Element(const std::string& id, const CollectionItemState& state)> item, CollectionGridOptions options = {});

} // namespace Glassier::Components
