#pragma once

#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/View.h>

#include <functional>

// The press of a button that has no glass, as NSButtonCell tracks it: highlighted while the pointer is inside, the action on a release
// inside; space acts as performClick:.
namespace Glassier::Components {

class PressInput : public Runtime::InputHandler {
public:
    // `focus` is where the focus ring goes: the whole control when it has no width.
    PressInput(Runtime::State<bool> highlighted, std::function<void()> action, bool enabled, FocusShape focus);
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override;
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override;
    bool Focusable() const override { return enabled_; }
    FocusShape Focus(Size size) const override;

private:
    Runtime::State<bool> highlighted_;
    std::function<void()> action_;
    bool enabled_;
    FocusShape focus_;
};

} // namespace Glassier::Components
