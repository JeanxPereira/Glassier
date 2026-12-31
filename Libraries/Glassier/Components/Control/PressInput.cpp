#include <Glassier/Components/PressInput.h>

#include <utility>

namespace Glassier::Components {

//@own: the input of one description, its highlight the view's State
PressInput::PressInput(Runtime::State<bool> highlighted, std::function<void()> action, bool enabled, FocusShape focus)
    : highlighted_(std::move(highlighted)), action_(std::move(action)), enabled_(enabled), focus_(focus) {}

//@own: the shape given, over the whole control when it has no width
Runtime::InputHandler::FocusShape PressInput::Focus(Size size) const {
    if (focus_.frame.width > 0.0) return focus_;
    return {{0.0, 0.0, size.width, size.height}, focus_.cornerRadius};
}

//@own: the press followed while it lasts; the router sends every event to the pressed control, and moves without a press as hover
void PressInput::OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) {
    using Phase = Runtime::PointerPhase;
    if (!enabled_) return;
    const bool inside = point.x >= 0.0 && point.y >= 0.0 && point.x < size.width && point.y < size.height;
    const auto highlight = [&](bool on) {
        if (*highlighted_ != on) highlighted_ = on;
    };
    switch (phase) {
    case Phase::Down: highlight(true); break;
    case Phase::Drag: highlight(inside); break;
    case Phase::Up:
        highlight(false);
        if (inside && action_) action_();
        break;
    case Phase::Leave:
    case Phase::Cancel: highlight(false); break;
    case Phase::Move: break;
    }
}

//@re D AppKit -[NSCell performClick:]
bool PressInput::OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) {
    if (!enabled_ || key != Runtime::Key::Space || phase != Runtime::KeyPhase::Down) return false;
    if (action_) action_();
    return true;
}

} // namespace Glassier::Components
