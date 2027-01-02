#include <Glassier/Components/SliderControl.h>

#include "Components/Phone/PhoneControl.h"

#include <Glassier/Components/Idiom.h>

#include <algorithm>
#include <utility>

namespace Glassier::Components {

namespace {

// The input of one description of a slider, over its node's tracker.
class Input final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    //@own: a slider's input at the value it was described with
    Input(const SliderControlView& view, Size knob, bool enabled) : view_(view), tracker_(*view.tracker), knob_(knob), enabled_(enabled) {}

    //@own: the press and the drag to the tracker, its value to the caller
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        if (!enabled_) return;
        using Phase = Runtime::PointerPhase;
        using Event = SliderTracker::Event;
        const Event event = phase == Phase::Down ? Event::Down : phase == Phase::Up ? Event::Up : phase == Phase::Move || phase == Phase::Drag ? Event::Move : Event::Leave;
        const std::optional<double> value = tracker_->Handle(event, point, size, knob_.width, view_.value);
        if (*view_.interaction != tracker_->State()) view_.interaction = tracker_->State();
        if (value) Take(*value);
    }

    // The arrows a twentieth of the whole each, Page Up to the most and Page Down to the least.
    //@re D AppKit -[NSSlider _moveInDirection:]
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        constexpr double kStep = 1.0 / 20.0;
        if (!enabled_ || phase == Runtime::KeyPhase::Up) return false;
        switch (key) {
        case Runtime::Key::Left:
        case Runtime::Key::Down: return Take(std::max(view_.value - kStep, 0.0)), true;
        case Runtime::Key::Right:
        case Runtime::Key::Up: return Take(std::min(view_.value + kStep, 1.0)), true;
        case Runtime::Key::PageUp: return Take(1.0), true;
        case Runtime::Key::PageDown: return Take(0.0), true;
        default: return false;
        }
    }
    bool Focusable() const override { return enabled_; }
    // The knob's contentShape(.focusEffect, Capsule).
    //@re D DesignLibrary DesignLibrary.MacLinearSliderKnob.body_getter
    FocusShape Focus(Size size) const override {
        const double centre = SliderKnobCenter(view_.value, size.width, knob_.width);
        return {{centre - knob_.width * 0.5, (size.height - knob_.height) * 0.5, knob_.width, knob_.height}, std::min(knob_.width, knob_.height) * 0.5};
    }

    //@own: the caller told of another value
    void Take(double value) {
        if (value != view_.value && view_.action) view_.action(value);
    }

private:
    SliderControlView view_;
    std::shared_ptr<SliderTracker> tracker_;
    Size knob_;
    bool enabled_;
};

//@re D AppKit -[NSSliderCell accessibilityRoleAttribute]
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const SliderDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::Slider, node.enabled = d.interaction != InteractionState::Disabled;
    node.range = {d.value, 0.0, 1.0, 1.0 / 20.0};
    node.adjust = Runtime::AccessibilityArrows(item);
    node.setValue = [input = std::static_pointer_cast<Input>(item.input)](double value) { input->Take(std::clamp(value, 0.0, 1.0)); };
}

} // namespace

//@own: the slider's leaf with its input
Runtime::Element SliderControlView::body() {
    if (!ownTrack && Runtime::Env<InterfaceIdiomKey>() == InterfaceIdiom::Phone) return PhoneSlider(value, action);
    const bool enabled = Runtime::Env<IsEnabledKey>();
    Runtime::LeafOptions leaf = SliderView{value, 0.0, enabled ? *interaction : InteractionState::Disabled, 0, (*tracker)->Motion(), ownTrack}.Leaf();
    const MacSizeClass size = MacSizeClassOf(Runtime::Env<ControlSizeKey>());
    leaf.input = std::make_shared<Input>(*this, Size{SliderKnobLength(size, false), SliderBreadth(size, false)}, enabled);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf));
}

//@own: Slider(value:) with the caller told of each value
Runtime::Element SliderControl(double value, std::function<void(double)> action) {
    return SliderControlView{value, std::move(action)};
}

} // namespace Glassier::Components
