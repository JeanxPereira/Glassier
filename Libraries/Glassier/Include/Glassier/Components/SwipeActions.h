#pragma once

#include <Glassier/Runtime/Layout.h>
#include <Glassier/Types.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

// What two fingers across a List's row bring out at its edge: SwiftUI's swipeActions(edge:allowsFullSwipe:content:) over NSTableViewRowAction on
// macOS 27.2.1 (26B131). Notes: AppKit\TableReorder26B131.md section 10, AppKit\SwipeActions26B131.md.
//
// The first action is the outermost, and the one a swipe to the end does: 0.8 of the row for a destructive one, 0.525 for another. A press
// anywhere else in the list closes the row.
//
// Open seams: SwipePressed (a pressed button's colour effect is not read), SwipeVelocityFilter (the fingers' speed is a mean of the last moves),
// SwipeCatchUp (the share of the others while the one swiped to the end takes the room), SwipeOtherEdge (a swipe back past the row's place stops
// there), SwipeMenu (an action that is a menu), SwipeAccessibility (a screen reader is told of the buttons only while they show), SwipeOccluded
// (a row partly out of sight can be swiped to the end, which AppKit does not let it).
namespace Glassier::Components {

struct SwipeAction {
    std::string title = {};
    std::string symbol = {};
    std::function<void()> action = {};
    bool destructive = false;          // red, and the row goes with it
    std::optional<Color> tint = {};    // in place of the system's red or blue
};

// What a row says of its two edges.
struct RowSwipes {
    std::vector<SwipeAction> leading, trailing;
    bool leadingFull = true, trailingFull = true;   // allowsFullSwipe
    bool Any() const { return !leading.empty() || !trailing.empty(); }
};

} // namespace Glassier::Components
