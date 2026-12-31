#pragma once

#include <Glassier/Types.h>

#include <cstdint>
#include <optional>

// SwiftUI's button gesture as macOS 27.2.1 (26B131) builds it: `_ButtonGesture.internalBody` makes a `PrimitiveButtonGesture` whose
// `PrimitiveButtonGestureCore` classifies each event's location, and whose `PrimitiveButtonGestureCallbacks.dispatch(phase:state:)`
// moves the press phase and says when the pressing callback and the action run. Notes: SwiftUICore\ButtonGesture26B131.md.
//
// Seams left: the `buttonOutset` environment's writers, `DelayedGesture`'s rule for a delay (the gesture's delay is 0 when unset), the
// `requiredTapCount(1)` filter on repeated clicks, and what disables a gesture on a disabled button.
namespace Glassier::Components {

// SpatialEvent.Kind as the outset reads it: a touch, or anything else (a mouse).
enum class ButtonPointerKind : std::uint8_t { Touch, Mouse };

// PrimitiveButtonGestureCore.Value's classification byte (makeValue(event:size:), 0x19b82f36c): 0 inside the bounds, 1 inside the
// bounds outset, 2 beyond.
enum class ButtonLocationClass : std::uint8_t { Inside = 0, Outset = 1, Beyond = 2 };

// ButtonPressPhase (pressPhase(_:), 0x19b8326e8): 0 no value, 1 pressing beyond the outset, 2 pressing inside it, 3 ended inside the
// bounds. Dispatch reaches 3 only through a phase that is not active, which it handles apart, so a state never holds it.
enum class ButtonPressPhase : std::uint8_t { Idle = 0, Beyond = 1, Inside = 2, Ended = 3 };

// The outset the Mac idiom gives an event (PrimitiveButtonGesture.outsetForIdiom, 0x19b830b0c): 16 for a touch, 0 otherwise;
// `environment` is EnvironmentValues.buttonOutset, which replaces it when set (makeValue reads the stored value first).
double ButtonOutset(ButtonPointerKind kind, std::optional<double> environment = std::nullopt);

// CGRectContainsPoint of (0, 0, size), else of that rectangle inset by -outset (CGRectInset): the minimum edges are inside, the
// maximum edges are not.
ButtonLocationClass ButtonClassifyLocation(Point location, Size size, double outset);

// pressPhase(_:) for a value of `locationClass`, `ended` when the phase is the ended one.
ButtonPressPhase ButtonPressPhaseOf(ButtonLocationClass locationClass, bool ended);

// What a dispatch asks of its caller: the pressing callback with this phase (SwiftUI's `_ButtonGesture` hands it `phase == 2` as a
// Bool), then the action when `action`.
struct ButtonGestureOutput {
    std::optional<ButtonPressPhase> pressing;
    bool action = false;
};

// The state of one button gesture: the press phase `dispatch` keeps, and the Core's mapping from events to phases.
class ButtonGesture {
public:
    // An active phase (a press, or the pointer moving with it held) at `location` in the gesture view's coordinates, `size` its size.
    ButtonGestureOutput Active(Point location, Size size, ButtonPointerKind kind, std::optional<double> outset = std::nullopt);
    // The ended phase (the release): the Core's mapPhase turns one beyond the outset into failed.
    ButtonGestureOutput End(Point location, Size size, ButtonPointerKind kind, std::optional<double> outset = std::nullopt);
    // PrimitiveButtonGestureCallbacks.cancel(state:).
    ButtonGestureOutput Cancel();

    // `phase == 2`: what the style's isPressed is.
    bool Pressed() const { return state_ == ButtonPressPhase::Inside; }
    ButtonPressPhase State() const { return state_; }
    // Whether a press is held (an active phase has been dispatched and no end, failure or cancel since).
    bool Held() const { return held_; }

private:
    enum class Phase { Active, Ended, Failed };
    ButtonGestureOutput Dispatch(Phase phase, ButtonLocationClass locationClass);

    ButtonPressPhase state_ = ButtonPressPhase::Idle;
    bool held_ = false;
};

} // namespace Glassier::Components
