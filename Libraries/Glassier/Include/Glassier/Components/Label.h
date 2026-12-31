#pragma once

#include <Glassier/Runtime/View.h>

#include <cstdint>
#include <string>

// SwiftUI's Label on macOS 27: a symbol and the title it stands for, in the environment's font. Notes: SwiftUICore\VisualModifiers26B131.md, section 9.
//
// Open seams: LabelContexts (the styles that a list, a sidebar, a grouped form and a toolbar give a label of their own are not taken from around it:
// labelStyle(_:) says which it is).
namespace Glassier::Components {

enum class LabelStyle : std::uint8_t { TitleAndIcon, IconOnly, TitleOnly };
struct LabelStyleKey {
    using Value = LabelStyle;
    static Value DefaultValue() { return LabelStyle::TitleAndIcon; }
};

Runtime::Element Label(std::string title, std::string symbol);
// The same with an icon of the program's own.
Runtime::Element Label(std::string title, Runtime::Element icon);

} // namespace Glassier::Components
