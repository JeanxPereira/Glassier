#include <Glassier/Components/FlexPointerRouting.h>

#include <cmath>

namespace Glassier::Components {

namespace {

//@re D CoreGraphics CGRectContainsPoint
bool RectContains(const Rect& rect, Point point) {
    // The minimum edges are inside, the maximum edges are not (judged: Tools\Glass\ButtonGestureCases.py).
    return point.x >= rect.x && point.x < rect.x + rect.width && point.y >= rect.y && point.y < rect.y + rect.height;
}

} // namespace

//@re D SwiftUICore static FlexInteraction.GestureFactory.makeComponent()
FlexEventMask FlexAllowedEvents(bool flexiGlassMacOS, bool flexiGlassMacOSPointer) {
    // With the macOS feature on the allowed raw value is touch (1), and touch and mouse (3) with the pointer feature too; with it
    // off, mouse (2) with the pointer feature, else 0.
    return {flexiGlassMacOS, flexiGlassMacOSPointer};
}

//@own: the router of one view's flex gesture, with the events its long press accepts
FlexPointerRouter::FlexPointerRouter(FlexEventMask allowed) : allowed_(allowed) {}

// One value of the long press's stream through FlexGestureModifier.action(v:): no start yet, the first location inside the frame is
// the start (the action runs with isActive, the start and a zero translation); a location outside clears it and runs nothing; with a
// start, the action runs with the start and the translation from it.
//@re D SwiftUICore FlexCoreInteractionModifier.FlexGestureModifier.action(v:)
FlexGestureStep FlexPointerRouter::Value(const FlexPointerEvent& event, const Rect& viewFrame) {
    FlexGestureStep step;
    step.pointer = event.pointer;
    if (!start_) {
        if (!RectContains(viewFrame, event.location)) return step;
        start_ = event.location;
        pointer_ = event.pointer;
        step.call = FlexGestureStep::Call::Begin;
        step.isActive = true;
        step.start = event.location;
        return step;
    }
    step.call = FlexGestureStep::Call::Drag;
    step.isActive = true;
    step.start = *start_;
    step.translation = {event.location.x - start_->x, event.location.y - start_->y};
    step.pointer = pointer_;
    return step;
}

// The stream ends (the stream's termination, and a cancel): the action runs with isActive false, the start the state held (or the
// origin when none was set) and a zero translation, when a start was set; the states clear.
//@re D SwiftUICore FlexCoreInteractionModifier.FlexGestureModifier.action(v:)
FlexGestureStep FlexPointerRouter::OnPointer(const FlexPointerEvent& event, const Rect& viewFrame) {
    FlexGestureStep step;
    const bool allowed = event.pointer == FlexPointer::Touch ? allowed_.touch : allowed_.mouse;
    if (!allowed) return step;
    switch (event.kind) {
    case FlexPointerEvent::Kind::Down:
        if (!event.primary || streaming_) return step;
        streaming_ = true;
        start_.reset();
        return Value(event, viewFrame);
    case FlexPointerEvent::Kind::Move:
        if (!streaming_) return step;
        return Value(event, viewFrame);
    case FlexPointerEvent::Kind::Up:
    case FlexPointerEvent::Kind::Cancel:
        if (!streaming_) return step;
        step.call = FlexGestureStep::Call::End;
        step.isActive = false;
        step.start = start_.value_or(Point{});
        step.pointer = start_ ? pointer_ : event.pointer;
        streaming_ = false;
        start_.reset();
        return step;
    }
    return step;
}

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.ResolvedMovement.updateValue
FlexMovementUpdate FlexMovementSampler::Sample(double time, Point origin, bool observed) {
    FlexMovementUpdate update;
    // A rule runs when one of its inputs (Time, Observing, the view origin) changed since its last run.
    if (evaluated_ && time == time_ && origin.x == origin_.x && origin.y == origin_.y && observed == observed_) return update;
    evaluated_ = true;
    time_ = time;
    origin_ = origin;
    observed_ = observed;
    if (observed) {
        sampling_ = true;
        update.action = FlexMovementUpdate::Action::Sample;
        update.origin = origin;
        update.time = time;
    } else if (sampling_) {
        sampling_ = false;
        update.action = FlexMovementUpdate::Action::Reset;
    }
    return update;
}

//@re D SwiftUICore FlexCoreInteractionModifier.FlexValue.ResolvedMovement.updateValue
std::optional<double> FlexMovementSampler::NextUpdate(double time, Point acceleration, double interval, double graphNextViews,
                                                      double graphNextGestures) {
    if (acceleration.x == 0.0 && acceleration.y == 0.0) return std::nullopt;
    const double wanted = time + (std::fabs(interval) < INFINITY ? interval : 0.0);
    if (wanted < graphNextViews && wanted < graphNextGestures) return wanted;
    return std::nullopt;
}

} // namespace Glassier::Components
