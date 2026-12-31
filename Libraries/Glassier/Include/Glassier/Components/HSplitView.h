#pragma once

#include <Glassier/Runtime/View.h>

#include <vector>

// SwiftUI's HSplitView and VSplitView: views side by side, or one over the other, with a line between two that the pointer drags
// (Notes\AppKit\DisclosureGroup26B131.md). How far it goes is each view's own frame: `.Frame({.minWidth = 100.0, .maxWidth = 300.0})`. As the
// whole is made larger or smaller, the views share it in proportion to their lengths, or it goes to the one of the greatest LayoutPriority.
//
// Open seams: SplitFirstSize (how an ideal length ranks against the sharing the first time; here the ideals are what is shared from),
// SplitOwnSize (the size of one that is offered none: here its views' ideal lengths).
namespace Glassier::Components {

Runtime::Element HSplitView(std::vector<Runtime::Element> children);
Runtime::Element VSplitView(std::vector<Runtime::Element> children);

} // namespace Glassier::Components
