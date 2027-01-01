#pragma once

#include <Glassier/Runtime/Layout.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

// What a layout did with each view, and what is likely wrong in it: for the inspector a program shows while it is made (GlassierApp/Inspector.h).
namespace Glassier::Runtime {

class Graph;

// A view as the last layout placed it.
struct LaidView {
    static constexpr std::size_t None = std::numeric_limits<std::size_t>::max();
    enum class Kind : std::uint8_t { View, Stack, Layout, Modifier, Leaf };
    std::uint64_t node = 0;
    std::size_t parent = None;   // its index in the same list, where it comes before the view
    Kind kind = Kind::View;
    std::string name;            // its type's without its namespaces, or the leaf's kind
    bool own = false;            // the program's type, not one of the kit's
    std::string id;              // the explicit one, without one empty
    std::string text;            // what a leaf says
    bool cut = false;            // and whether it ends before its end
    Rect frame{};                // in its tree, with what the scroll views around it have moved
    std::optional<Rect> viewport = {};   // what the scroll views around it show
    bool scrollsAcross = false, scrollsDown = false;   // whether one of those goes that way
    bool moved = false;          // an offset, a position or a matched geometry has taken it from its place on purpose
    bool hidden = false;         // drawn at no opacity
    Size ideal{};                // a leaf's size when nothing limits it
    std::optional<Axis> axis = {};       // a stack's
    std::vector<LayoutAmount> amounts;   // what Adjust changes
};

// Every view that shows, its parent before it.
std::vector<LaidView> Inspect(const Graph& graph);
// One of its amounts is another from the next layout on, until the view goes. False when there is no such amount.
bool Adjust(Graph& graph, std::uint64_t node, std::size_t amount, double value);

struct LayoutWarning {
    enum class Kind : std::uint8_t {
        TextCut,    // a text ends before its end
        Outside,    // a part is past what shows, where nothing scrolls to it
        Overlap,    // two children of a stack are drawn over each other
    };
    Kind kind;
    std::size_t view = 0, other = LaidView::None;   // indices in the list; the other one of an Overlap
    std::string message;   // what is wrong, where and by how much
};

// What is likely a mistake in a layout of `size`. Views that are moved, hidden or of a ZStack may be over others; those are not told.
std::vector<LayoutWarning> LayoutWarnings(const std::vector<LaidView>& views, Size size);

// Where a view is, from the program's nearest view down: `Sidebar > HStack > Text "Inbox"`.
std::string PathOf(const std::vector<LaidView>& views, std::size_t view);

} // namespace Glassier::Runtime
