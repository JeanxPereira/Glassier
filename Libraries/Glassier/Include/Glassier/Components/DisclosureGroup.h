#pragma once

#include <Glassier/Runtime/View.h>

#include <optional>
#include <string>
#include <vector>

// SwiftUI's DisclosureGroup: a line with a triangle that shows and hides what is under it (Notes\AppKit\DisclosureGroup26B131.md). The triangle
// alone takes the press. What it shows is as large as it likes, in the middle of the group, and opens downward.
//
// Open seams: DisclosureInList (in a List or a Form the group is a row of its own look; here it is this one everywhere), DisclosureTint (how the
// triangle's colour answers a press and an inactive window: here it is the label's).
namespace Glassier::Components {

struct DisclosureGroupView {
    Runtime::Element label;
    std::vector<Runtime::Element> content;
    std::optional<Runtime::Binding<bool>> expanded = {};   // without one the group keeps it, closed at first
    Runtime::State<bool> own = false;
    Runtime::Element body() const;
};

// DisclosureGroup(_:isExpanded:content:).
Runtime::Element DisclosureGroup(Runtime::Element label, Runtime::Binding<bool> expanded, std::vector<Runtime::Element> content);
Runtime::Element DisclosureGroup(std::string title, Runtime::Binding<bool> expanded, std::vector<Runtime::Element> content);
// DisclosureGroup(_:content:).
Runtime::Element DisclosureGroup(std::string title, std::vector<Runtime::Element> content);

} // namespace Glassier::Components
