#pragma once

#include <Glassier/Components/SwipeActions.h>
#include <Glassier/Runtime/View.h>

#include <string>

namespace Glassier::Components {

struct RowSwipesKey {
    using Value = RowSwipes;
};

// A list's row with what a swipe brings out over its ground, `inset` from its sides. `open` is the id of the row whose buttons show: another
// takes it, and a press beside them clears it.
Runtime::Element SwipingRow(Runtime::Element row, std::string id, RowSwipes swipes, Runtime::Binding<std::string> open, double inset);

} // namespace Glassier::Components
