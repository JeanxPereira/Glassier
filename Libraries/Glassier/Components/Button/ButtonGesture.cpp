#include <Glassier/Components/ButtonGesture.h>

namespace Glassier::Components {

namespace {

//@re D CoreGraphics CGRectContainsPoint
bool RectContains(double x, double y, double width, double height, Point point) {
    // The minimum edges are inside, the maximum edges are not (judged: Tools\Glass\ButtonGestureCases.py).
    return point.x >= x && point.x < x + width && point.y >= y && point.y < y + height;
}

} // namespace

//@re D SwiftUI PrimitiveButtonGesture.outsetForIdiom(_:event:)
double ButtonOutset(ButtonPointerKind kind, std::optional<double> environment) {
    // makeValue(event:size:) takes the stored outset (EnvironmentValues.buttonOutset) when it is set, else the idiom's: on the Mac
    // idiom 16 for a touch event and 0 for any other (the pad, 25, and the watch, 10 or 70, are other idioms).
    if (environment) return *environment;
    return kind == ButtonPointerKind::Touch ? 16.0 : 0.0;
}

//@re D SwiftUI PrimitiveButtonGestureCore.makeValue(event:size:)
ButtonLocationClass ButtonClassifyLocation(Point location, Size size, double outset) {
    if (RectContains(0.0, 0.0, size.width, size.height, location)) return ButtonLocationClass::Inside;
    // CGRectInset(rect, -outset, -outset)
    if (RectContains(-outset, -outset, size.width + 2.0 * outset, size.height + 2.0 * outset, location)) return ButtonLocationClass::Outset;
    return ButtonLocationClass::Beyond;
}

//@re D SwiftUI specialized PrimitiveButtonGestureCallbacks.pressPhase(_:)
ButtonPressPhase ButtonPressPhaseOf(ButtonLocationClass locationClass, bool ended) {
    if (locationClass == ButtonLocationClass::Inside) return ended ? ButtonPressPhase::Ended : ButtonPressPhase::Inside;
    if (locationClass == ButtonLocationClass::Outset) return ButtonPressPhase::Inside;
    return ButtonPressPhase::Beyond;
}

// PrimitiveButtonGestureCallbacks.dispatch(phase:state:) for the callbacks `_ButtonGesture.internalBody` builds: a pressing action of
// the phase kind (kind byte 0, called on every change of phase) and an action. Active: when the phase changes, the pressing
// callback with the new phase. Ended: the pressing callback with 0 first when the state is 2, then the action (closure #2), else the
// action alone (closure #3). Failed: the pressing callback with 0 when the state is 2 (closure #1). Each leaves the state at 0.
//@re D SwiftUI PrimitiveButtonGestureCallbacks.dispatch(phase:state:)
ButtonGestureOutput ButtonGesture::Dispatch(Phase phase, ButtonLocationClass locationClass) {
    ButtonGestureOutput out;
    if (phase == Phase::Active) {
        const ButtonPressPhase next = ButtonPressPhaseOf(locationClass, false);
        if (next != state_) out.pressing = next;
        state_ = next;
        held_ = true;
        return out;
    }
    if (phase == Phase::Ended) {
        if (state_ == ButtonPressPhase::Inside) out.pressing = ButtonPressPhase::Idle;
        out.action = true;
    } else if (state_ == ButtonPressPhase::Inside) {
        out.pressing = ButtonPressPhase::Idle;
    }
    state_ = ButtonPressPhase::Idle;
    held_ = false;
    return out;
}

//@re D SwiftUI PrimitiveButtonGestureCore.makeValue(event:size:)
ButtonGestureOutput ButtonGesture::Active(Point location, Size size, ButtonPointerKind kind, std::optional<double> outset) {
    return Dispatch(Phase::Active, ButtonClassifyLocation(location, size, ButtonOutset(kind, outset)));
}

// The Core's mapPhase (closure #2 in closure #1 in PrimitiveButtonGestureCore.body.getter, 0x19b82edb0): an ended event classified
// beyond the outset (class 2) makes the phase failed; any other keeps the value.
//@re D SwiftUI closure #2 in closure #1 in PrimitiveButtonGestureCore.body.getter
ButtonGestureOutput ButtonGesture::End(Point location, Size size, ButtonPointerKind kind, std::optional<double> outset) {
    const ButtonLocationClass locationClass = ButtonClassifyLocation(location, size, ButtonOutset(kind, outset));
    return Dispatch(locationClass == ButtonLocationClass::Beyond ? Phase::Failed : Phase::Ended, locationClass);
}

//@re D SwiftUI protocol witness for GestureCallbacks.cancel(state:) in conformance PrimitiveButtonGestureCallbacks
ButtonGestureOutput ButtonGesture::Cancel() {
    ButtonGestureOutput out;
    if (state_ == ButtonPressPhase::Inside) out.pressing = ButtonPressPhase::Idle;
    state_ = ButtonPressPhase::Idle;
    held_ = false;
    return out;
}

} // namespace Glassier::Components
