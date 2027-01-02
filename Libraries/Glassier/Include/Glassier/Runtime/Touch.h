#pragma once

#include <Glassier/Runtime/Input.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

// Fingers on a screen, told to a window's content as what it knows already: a press, a scroll with its phases, or two fingers' TransformEvent.
// Who has a finger is UIScrollView's rule (Glassier-Evidence Notes/UIKit/ScrollViewTouch24B156.md): over what scrolls, the press waits 0.15 s; a finger that
// has gone 10 points by then, along a way it scrolls, scrolls it. After that the press is the content's, and the scroll still takes it from
// any but the controls that keep their finger. A finger has no hover: it leaves as it lifts.
//
// Open seams: TouchMenuDelay (a finger opens a context menu after a long press's half a second; UIKit's own times are not read), TouchSlop (the factor of a finger's own sloppiness on the 10 points, here 1), TouchPanCentroid (two fingers that scroll move the
// content by the first one's way, not by the middle between them).
namespace Glassier::Runtime {

// One finger. `id` is the system's while it is down.
struct TouchEvent {
    std::uint32_t id = 0;
    TouchPhase phase = TouchPhase::Began;
    Point position{};
    double time = 0.0;   // seconds
    KeyModifiers modifiers = {};
};

// What there is for a finger at a point.
struct TouchTarget {
    bool across = false, down = false;   // the ways something there scrolls
    bool scrolling = false;              // it goes on from an earlier scroll: the finger stops it and has it at once
    bool keeps = false;                  // the control there keeps its press from the scroll (InputHandler::KeepsTouch)
    bool transforms = false;             // a view has a gesture for two fingers
    bool menu = false;                   // a view has something for a press of the other button, which a finger that stays there is
};

class TouchRouter {
public:
    struct Sinks {
        std::function<TouchTarget(Point)> target;   // none: a press and nothing else
        std::function<void(PointerPhase phase, Point point, int clicks, KeyModifiers modifiers)> pointer;
        std::function<void(Point point, KeyModifiers modifiers)> secondary;
        std::function<void(const ScrollEvent&)> scroll;
        std::function<void(const TransformEvent&)> transform;
    };
    explicit TouchRouter(Sinks sinks) : sinks_(std::move(sinks)) {}

    void Touch(const TouchEvent& event);
    // When the press that waits is told, or a long one is the other button's, and the call that does it.
    std::optional<double> Due() const;
    void Step(double now);
    // The system took the fingers away: what was on is cancelled.
    void Cancel();
    bool Touching() const { return !fingers_.empty(); }

private:
    enum class Mode : std::uint8_t { Spent, Waiting, Pressing, Scrolling, Transforming };
    struct Finger {
        std::uint32_t id;
        Point start, at;
    };
    void Press();
    void Move(const TouchEvent& event, Point before);
    void Lift(const TouchEvent& event);
    void Scroll(ScrollPhase phase, Point by);
    void Transform(TouchPhase phase);
    Point Between() const { return {(fingers_[0].at.x + fingers_[1].at.x) * 0.5, (fingers_[0].at.y + fingers_[1].at.y) * 0.5}; }
    Point Apart() const { return {fingers_[1].at.x - fingers_[0].at.x, fingers_[1].at.y - fingers_[0].at.y}; }

    Sinks sinks_;
    std::vector<Finger> fingers_;
    Mode mode_ = Mode::Spent;
    TouchTarget target_;
    Point pressed_{};            // where the first finger came down
    double began_ = 0.0;
    KeyModifiers held_ = {};
    int clicks_ = 1;
    bool still_ = false;         // the press has not left its place
    std::optional<double> tapped_;   // when the last tap lifted, and where it was
    Point tappedAt_{};
    double distance_ = 0.0, rotation_ = 0.0;   // the fingers' first distance, and how far their line has turned
    Point line_{};
};

} // namespace Glassier::Runtime
