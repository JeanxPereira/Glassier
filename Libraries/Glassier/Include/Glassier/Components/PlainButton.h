#pragma once

#include <Glassier/Runtime/View.h>

#include <functional>
#include <optional>
#include <string>

// `.buttonStyle(.plain)`: the label alone, any view, at an opacity that says its state (Notes: SwiftUI\PlainControls26B131.md). A pointer over it
// changes nothing, and the change is at once: a ButtonStyle's button has no animation of its own. ActionButton takes the same look from
// `.ButtonStyle(ButtonStyle::Plain())`.
//
// Seams: PlainButtonHitShape (the label's whole frame takes the press; which of its parts do is not read), PlainButtonFocusShape (the ring
// goes around that frame, with square corners).
namespace Glassier::Components {

struct PlainButtonView {
    Runtime::Element label;
    std::function<void()> action;
    Runtime::State<bool> pressed = false;
    Runtime::Element body();
};

Runtime::Element PlainButton(Runtime::Element label, std::function<void()> action);

// The label's opacity.
double PlainButtonOpacity(bool enabled, bool pressed);
// Label(title, systemImage:) in the default font: the symbol, the title, or the two (TitleAndIconLabelStyle).
Runtime::Element PlainButtonLabel(std::string title, std::optional<std::string> systemImage);
// Whether the environment's button style is the plain one, for the view whose body is running.
bool HasPlainButtonStyle();

} // namespace Glassier::Components
