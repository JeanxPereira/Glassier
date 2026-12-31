#pragma once

#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <functional>

// SwiftUI's ColorPicker: a colour well that opens the system's colour panel and hears each colour it sets while it is being chosen. A click
// makes the well active, alone or with those already active when shift is held; another click, a well that takes the panel in its place and
// the panel's close end that. The panel follows a colour the program writes while the well is active.
//
// The well's shape is the environment's: `.ButtonBorderShape(Capsule)`, a circle, or a rounded rectangle of any radius; its size,
// `.ControlSize`'s. A view of the program's own can stand in its place. A colour can be dragged from a well to another.
// Notes: AppKit\ColorWell26B131.md.
namespace Glassier::Components {

// NSColorWell's styles. The default opens the colour panel; Minimal is all colour and opens a grid of colours under it, with a button for the panel;
// Expanded opens the grid from its colour and the panel from the button beside it.
enum class ColorWellStyle : std::uint8_t { Default, Minimal, Expanded };

struct ColorPickerOptions {
    // supportsOpacity: without it the panel hides its opacity and the colour is opaque.
    bool opacity = true;
    ColorWellStyle style = ColorWellStyle::Default;
};

Runtime::Element ColorPicker(Runtime::Binding<Color> selection, ColorPickerOptions options = {});
// `look` is the button's: described again with each colour, and told whether the panel is open for it.
Runtime::Element ColorPicker(Runtime::Binding<Color> selection, std::function<Runtime::Element(Color color, bool active)> look, ColorPickerOptions options = {});

} // namespace Glassier::Components
