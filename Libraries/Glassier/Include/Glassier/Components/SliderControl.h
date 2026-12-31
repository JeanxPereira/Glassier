#pragma once

#include <Glassier/Components/Slider.h>
#include <Glassier/Runtime/Input.h>

#include <functional>
#include <memory>

// A slider that takes its own input on the Runtime: Slider(value:), its drag by SliderTracker, its keys NSSlider's.
namespace Glassier::Components {

struct SliderControlView {
    double value = 0.0;   // normalized
    std::function<void(double)> action;
    bool ownTrack = false;   // the caller draws the track, behind it
    Runtime::State<InteractionState> interaction = InteractionState::Idle;
    Runtime::State<std::shared_ptr<SliderTracker>> tracker = std::make_shared<SliderTracker>();
    Runtime::Element body();
};

Runtime::Element SliderControl(double value, std::function<void(double)> action);
// Slider(value: $value).
//@own: the binding's value and its write
inline Runtime::Element SliderControl(Runtime::Binding<double> value) { return SliderControl(*value, value.Setter()); }
//@own: Slider(value:) over a binding: the control that takes its own input
inline Runtime::Element Slider(Runtime::Binding<double> value) { return SliderControl(std::move(value)); }

} // namespace Glassier::Components
