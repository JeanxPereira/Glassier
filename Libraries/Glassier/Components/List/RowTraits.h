#pragma once

#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

// What a row says of itself to the list it is in (Element::ListRowInsets, ListRowSeparator, ListRowSeparatorTint), on a Mac and on an iPhone.
namespace Glassier::Components {

struct RowInsetsKey {
    using Value = Runtime::EdgeInsets;
};
struct RowSeparatorKey {
    using Value = bool;
};
struct RowSeparatorTintKey {
    using Value = Color;
};

} // namespace Glassier::Components
