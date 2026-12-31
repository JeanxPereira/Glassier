#pragma once

#include <Glassier/Runtime/View.h>

#include <vector>

namespace Glassier::Runtime::Detail {

// The children with each GridRow among them as its cells: outside a Grid a row only groups them.
std::vector<Element> Ungrouped(std::vector<Element> children);

} // namespace Glassier::Runtime::Detail
