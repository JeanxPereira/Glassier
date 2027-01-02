#include <Glassier/Runtime/Touch.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Glassier::Runtime {

namespace {

constexpr double kPanBegins = 10.0;     // UIPanGestureRecognizer's hysteresis
constexpr double kBetweenTaps = 0.35;   // RepeatGesture.maximumDelay
constexpr double kLongPress = 0.5;       // LongPressGesture's minimumDuration
constexpr double kTapsApart = 45.0;     // UITapRecognizer's allowable movement

//@re D UIKitCore -[UIScrollView _touchDelayForScrollDetection]
double PressDelay() { return 0.15; }

// What is left of an axis's way once the distance that began the pan is taken out of it.
//@re D UIKitCore -[UIPanGestureRecognizer _removeHysteresisFromTranslation]
double PastHysteresis(double way) { return std::copysign(std::max(std::abs(way) - kPanBegins, 0.0), way); }

} // namespace

//@own: a finger by its phase; one the system never told the start of is nobody's
void TouchRouter::Touch(const TouchEvent& event) {
    held_ = event.modifiers;
    if (event.phase == TouchPhase::Cancelled) return Cancel();
    const auto finger = std::ranges::find(fingers_, event.id, &Finger::id);
    if (event.phase == TouchPhase::Began) {
        if (finger != fingers_.end()) return;
        fingers_.push_back({event.id, event.position, event.position});
        if (fingers_.size() == 2 && mode_ != Mode::Spent && mode_ != Mode::Transforming) {
            if (!sinks_.transform || !sinks_.target || !sinks_.target(Between()).transforms) return;
            const Mode was = std::exchange(mode_, Mode::Transforming);
            if (was == Mode::Pressing) sinks_.pointer(PointerPhase::Cancel, pressed_, clicks_, held_), sinks_.pointer(PointerPhase::Leave, pressed_, 1, held_);
            if (was == Mode::Scrolling) Scroll(ScrollPhase::Ended, {});
            line_ = Apart(), distance_ = std::hypot(line_.x, line_.y), rotation_ = 0.0;
            return Transform(TouchPhase::Began);
        }
        if (fingers_.size() > 1) return;
        pressed_ = event.position, began_ = event.time;
        const bool again = tapped_ && event.time - *tapped_ <= kBetweenTaps && std::hypot(pressed_.x - tappedAt_.x, pressed_.y - tappedAt_.y) <= kTapsApart;
        clicks_ = again ? clicks_ + 1 : 1, tapped_.reset();
        target_ = sinks_.target ? sinks_.target(pressed_) : TouchTarget{};
        if (!sinks_.scroll) target_.across = target_.down = target_.scrolling = false;
        if (target_.scrolling) return mode_ = Mode::Scrolling, Scroll(ScrollPhase::Began, {});
        if (target_.across || target_.down) mode_ = Mode::Waiting;
        else Press();
        return;
    }
    if (finger == fingers_.end()) return;
    const Point before = std::exchange(finger->at, event.position);
    const bool first = finger == fingers_.begin();
    if (event.phase == TouchPhase::Moved) {
        if (mode_ == Mode::Transforming && finger - fingers_.begin() < 2) {
            const Point was = std::exchange(line_, Apart());
            rotation_ += std::atan2(was.x * line_.y - was.y * line_.x, was.x * line_.x + was.y * line_.y);
            Transform(TouchPhase::Moved);
        } else if (first) Move(event, before);
        return;
    }
    if (mode_ == Mode::Transforming) {
        if (finger - fingers_.begin() < 2) mode_ = Mode::Spent, Transform(TouchPhase::Ended);
    } else if (first) Lift(event);
    std::erase_if(fingers_, [&](const Finger& f) { return f.id == event.id; });
}

//@own: the content is told of the press where the finger came down
void TouchRouter::Press() {
    mode_ = Mode::Pressing, still_ = true;
    sinks_.pointer(PointerPhase::Down, pressed_, clicks_, held_);
}

// A scroll view begins along the ways it scrolls alone; a finger that goes the other way is the content's.
//@re D UIKitCore -[UIScrollView touchesShouldCancelInContentView:]
void TouchRouter::Move(const TouchEvent& event, Point before) {
    if (mode_ == Mode::Scrolling) return Scroll(ScrollPhase::Changed, {event.position.x - before.x, event.position.y - before.y});
    if (mode_ != Mode::Waiting && mode_ != Mode::Pressing) return;
    const Point way{event.position.x - pressed_.x, event.position.y - pressed_.y};
    const bool far = std::abs(way.x) >= kPanBegins || std::abs(way.y) >= kPanBegins;
    const bool scrolls = (target_.across && std::abs(way.x) >= kPanBegins) || (target_.down && std::abs(way.y) >= kPanBegins);
    if (scrolls && (mode_ == Mode::Waiting || !target_.keeps)) {
        if (std::exchange(mode_, Mode::Scrolling) == Mode::Pressing) sinks_.pointer(PointerPhase::Cancel, before, clicks_, held_), sinks_.pointer(PointerPhase::Leave, before, 1, held_);
        Scroll(ScrollPhase::Began, {});
        return Scroll(ScrollPhase::Changed, {PastHysteresis(way.x), PastHysteresis(way.y)});
    }
    if (mode_ == Mode::Waiting && !far) return;
    if (mode_ == Mode::Waiting) Press();
    still_ = still_ && !far;
    sinks_.pointer(PointerPhase::Move, event.position, 1, held_);
}

//@own: what the first finger was doing is over; a tap that the press still waited for is a whole one
void TouchRouter::Lift(const TouchEvent& event) {
    if (mode_ == Mode::Waiting) Press();
    const Mode was = std::exchange(mode_, Mode::Spent);
    if (was == Mode::Scrolling) return Scroll(ScrollPhase::Ended, {});
    if (was != Mode::Pressing) return;
    tapped_ = event.time, tappedAt_ = pressed_;
    sinks_.pointer(PointerPhase::Up, event.position, clicks_, held_);
    sinks_.pointer(PointerPhase::Leave, event.position, 1, held_);
}

//@own: the scroll view is told where the finger came down, which is the one it scrolls
void TouchRouter::Scroll(ScrollPhase phase, Point by) {
    ScrollEvent event;
    event.position = pressed_, event.phase = phase, event.pointsX = by.x, event.points = by.y, event.modifiers = held_, event.touch = true;
    sinks_.scroll(event);
}

//@own: the two fingers as they are
void TouchRouter::Transform(TouchPhase phase) {
    sinks_.transform({phase, Between(), distance_ > 0.0 ? std::hypot(line_.x, line_.y) / distance_ : 1.0, rotation_});
}

//@own: see the header
std::optional<double> TouchRouter::Due() const {
    if (mode_ == Mode::Waiting) return began_ + PressDelay();
    return mode_ == Mode::Pressing && still_ && target_.menu && sinks_.secondary ? std::optional(began_ + kLongPress) : std::nullopt;
}

//@own: see the header
void TouchRouter::Step(double now) {
    const std::optional<double> due = Due();
    if (!due || now < *due) return;
    if (mode_ == Mode::Waiting) return Press();
    mode_ = Mode::Spent, tapped_.reset();
    sinks_.pointer(PointerPhase::Cancel, pressed_, clicks_, held_), sinks_.pointer(PointerPhase::Leave, pressed_, 1, held_);
    sinks_.secondary(pressed_, held_);
}

//@own: see the header
void TouchRouter::Cancel() {
    const Mode was = std::exchange(mode_, Mode::Spent);
    tapped_.reset();
    if (was == Mode::Pressing) sinks_.pointer(PointerPhase::Cancel, pressed_, clicks_, held_), sinks_.pointer(PointerPhase::Leave, pressed_, 1, held_);
    if (was == Mode::Scrolling) Scroll(ScrollPhase::Cancelled, {});
    if (was == Mode::Transforming) Transform(TouchPhase::Cancelled);
    fingers_.clear();
}

} // namespace Glassier::Runtime
