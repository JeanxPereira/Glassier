#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/GlassButtonMetrics.h>
#include <Glassier/Runtime/Accessibility.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <functional>
#include <memory>

// NSColorWell's minimal and expanded styles as DesignLibrary draws them. Notes: AppKit\ColorWell26B131.md, its second pass.
namespace Glassier::Components {

// MacColorSwatchEngineering in a clip of `radius` with ControlBorderShapeStyle's line inside it: the colour; under one with an alpha, black above
// and white below a diagonal, `split` in from the sides; a red line for no colour.
Runtime::Element ColorSwatch(const Color& color, double split, double radius);

// The radius of the environment's border shape for a well of a size, which a circle narrows.
double ColorWellRadius(Size& size);

struct ColorWellPresses {
    std::function<void(Runtime::KeyModifiers)> color;    // on the colour
    std::function<void(Runtime::KeyModifiers)> button;   // on the expanded well's button
};
// `around` is put on the part with the colour, which the popover points at.
Runtime::Element MinimalColorWell(const Color& color, ColorWellPresses presses, std::function<Runtime::Element(Runtime::Element)> around);
Runtime::Element ExpandedColorWell(const Color& color, bool active, ColorWellPresses presses, std::function<Runtime::Element(Runtime::Element)> around);

// A press that is told the keys held at its end.
std::shared_ptr<Runtime::InputHandler> ColorWellPress(Runtime::State<bool> highlighted, std::function<void(Runtime::KeyModifiers)> action, bool enabled, Runtime::InputHandler::FocusShape focus);
// What a well is to a screen reader, at its colour.
Runtime::AccessibilityProperties ColorWellSaid(const Color& color, std::function<void()> press = {});

} // namespace Glassier::Components
