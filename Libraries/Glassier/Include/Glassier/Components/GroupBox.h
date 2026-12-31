#pragma once

#include <Glassier/Runtime/View.h>

#include <concepts>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// SwiftUI's GroupBox: views that belong together on a plate, a small label over it (Notes\DesignLibrary\GroupBox26B131.md, SwiftUI\
// LabeledSpacing26B131.md). As large as its content.
//
// Open seams: GroupBoxBorder (the line around it when the system shows borders: no such setting reaches a view yet).
namespace Glassier::Components {

inline constexpr double GroupBoxCorner = 12.0;

struct GroupBoxView {
    std::optional<Runtime::Element> label;
    std::vector<Runtime::Element> content;
    Runtime::Element body() const;
};

// GroupBox(label:content:), GroupBox(_:content:) and GroupBox(content:): several views stand one under the other.
Runtime::Element GroupBox(Runtime::Element label, std::vector<Runtime::Element> content);
Runtime::Element GroupBox(std::string title, std::vector<Runtime::Element> content);
Runtime::Element GroupBox(std::vector<Runtime::Element> content);

} // namespace Glassier::Components
