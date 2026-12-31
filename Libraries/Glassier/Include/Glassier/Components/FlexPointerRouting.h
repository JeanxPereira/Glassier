#pragma once

#include <Glassier/Components/GlassFlexMotion.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <optional>

// How pointer events reach a glass's interactive flex, and when its movement is sampled, as SwiftUICore (26B131) builds it.
// Notes: SwiftUICore\FlexPointerRouting26B131.md.
//
// The flex's gesture is a long press component (`FlexInteraction.GestureFactory.makeComponent`, 0x190c17850) attached beside the
// view's own gestures, simultaneous with any of them. `FlexCoreInteractionModifier.FlexGestureModifier.action(v:)` (0x190c1d820)
// turns the stream of its values (a location in the host's global space and the event mask of the events) into the
// PlatformFlexInteractionGestureState the FlexValue rules read: the press counts from the first value inside the modifier's
// `viewFrame`, the translation is the pointer's offset from it, and the end clears it. The movement source is not the pointer: it is
// the view origin, sampled by `ResolvedMovement.updateValue` (0x190c2128c) on the view graph's updates.
//
// Seams left: the Gestures framework's recogniser (when a long press component with these parameters begins, ends or is cancelled:
// the host's down, move, up and cancel stand for it), the default of the `flexiGlassMacOSPointer` feature flag, the three other
// GestureRelations the flex gesture declares beside `simultaneous(with: .any)`, and the graph's update interval (the host's frame
// clock stands for it).
namespace Glassier::Components {

// PlatformFlexInteractionGestureState.EventMask: touch 1, mouse 2 (`makeComponent`'s allowed events, and its value's mask).
struct FlexEventMask {
    bool touch = false;
    bool mouse = false;
    bool operator==(const FlexEventMask&) const = default;
};

// The events the flex's long press accepts (`FlexInteraction.GestureFactory.makeComponent`, 0x190c17850): with FlexiGlassMacOSFeature
// on, touch, and touch and mouse when FlexiGlassMacOSPointerFeature is on too; with it off, the mouse alone when the pointer feature
// is on, else none.
FlexEventMask FlexAllowedEvents(bool flexiGlassMacOS, bool flexiGlassMacOSPointer);

// One pointer event of the host, in the host's global space (the space `viewFrame` and the view origin are in).
struct FlexPointerEvent {
    enum class Kind { Down, Move, Up, Cancel };
    Kind kind = Kind::Move;
    Point location{};
    FlexPointer pointer = FlexPointer::Mouse;
    bool primary = true; // the primary button (the long press requires ButtonMask.primary); a touch is primary
};

// What an event does to the flex's gesture state.
struct FlexGestureStep {
    enum class Call { None, Begin, Drag, End };
    Call call = Call::None;
    bool isActive = false;       // PlatformFlexInteractionGestureState.isActive
    Point start{};               // startLocation (global)
    Point translation{};         // the pointer's offset from it
    FlexPointer pointer = FlexPointer::Mouse; // the mask of the value: the cursor set for a mouse, else the touch set
};

// The flex gesture of one view: `OnPointer` per host pointer event, `viewFrame` the view's frame in the global space (the
// modifier's `viewFrame`; for a glass button its glass bounds).
class FlexPointerRouter {
public:
    explicit FlexPointerRouter(FlexEventMask allowed = FlexAllowedEvents(true, true));

    // `action(v:)`'s step for one value of the long press's stream. A down begins the stream; while no start is set each value
    // is tested against `viewFrame` (CGRectContainsPoint, the maximum edges outside) and the first inside one is the start; once
    // set, each value gives the translation from it; an up or a cancel ends the stream (isActive false, the translation zero).
    // Events the mask does not allow, a non-primary down, and events with no stream open give Call::None.
    FlexGestureStep OnPointer(const FlexPointerEvent& event, const Rect& viewFrame);

    bool Streaming() const { return streaming_; }
    bool Started() const { return start_.has_value(); }

private:
    FlexGestureStep Value(const FlexPointerEvent& event, const Rect& viewFrame);

    FlexEventMask allowed_;
    bool streaming_ = false;
    std::optional<Point> start_;
    FlexPointer pointer_ = FlexPointer::Mouse;
};

// Drives a GlassFlexState (or anything with its Begin(Point, Rect), Drag(Point) and End()) with a step: Begin at the start, Drag with
// the pointer's location (start + translation), End on the end.
template <class Flex>
void FlexApplyStep(Flex& flex, const FlexGestureStep& step, const Rect& viewFrame) {
    switch (step.call) {
    case FlexGestureStep::Call::Begin: flex.Begin(step.start, viewFrame); break;
    case FlexGestureStep::Call::Drag: flex.Drag({step.start.x + step.translation.x, step.start.y + step.translation.y}); break;
    case FlexGestureStep::Call::End: flex.End(); break;
    case FlexGestureStep::Call::None: break;
    }
}

// ResolvedMovement.updateValue (0x190c2128c) on the view graph's updates. The rule reads three inputs, Time, Observing and the
// view origin (the global position of the modified view), and runs when one changed. While observed it adds a sample of the origin at
// the update's Time (`addSample(_:timestamp:)`), and when the resulting acceleration is not zero it asks the graph for another update
// at Time + the graph's nextUpdateInterval, if that is sooner than what the graph already wants; when no longer observed it resets
// the integrator once and its output is zero.
struct FlexMovementUpdate {
    enum class Action { None, Sample, Reset };
    Action action = Action::None;
    Point origin{};     // for Sample
    double time = 0.0;  // for Sample
};

class FlexMovementSampler {
public:
    // One graph update at `time` (the host's frame clock), the view at `origin`, the movement observed or not. The first call
    // always evaluates.
    FlexMovementUpdate Sample(double time, Point origin, bool observed);

    // The next view update the movement asks for after an evaluation that left `acceleration`: Time + `interval` (the graph's
    // nextUpdateInterval, 0 when not finite), when the acceleration is not zero and that is sooner than `graphNextViews` (the time
    // the graph already has set for its next views update) and `graphNextGestures`; otherwise none.
    static std::optional<double> NextUpdate(double time, Point acceleration, double interval, double graphNextViews, double graphNextGestures);

private:
    bool evaluated_ = false;
    double time_ = 0.0;
    Point origin_{};
    bool observed_ = false;
    bool sampling_ = false; // the integrator holds samples (self+24 of the rule)
};

} // namespace Glassier::Components
