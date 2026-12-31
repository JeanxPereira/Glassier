#include <Glassier/Window/Zoom.h>

#include <algorithm>
#include <cmath>

namespace Glassier::Window {

namespace {

constexpr double kPi = 3.14159265358979323846;

//@re D AppKit +[NSMoveHelper _windowAnimationVelocity]
constexpr double kDefaultResizeTime = 0.2; // NSWindowResizeTime

//@re D AppKit +[NSMoveHelper _windowAnimationVelocity]
constexpr double kVelocityNumerator = 150.0;

//@re D AppKit -[NSWindow animationResizeTime:]
constexpr double kLongestDuration = 0.35;

//@re D AppKit -[NSWindow animationResizeTime:]
constexpr double kDistanceUnit = 100.0;

//@re D AppKit -[NSWindow animationResizeTime:]
constexpr double kDurationScale = 181.0;

//@re D AppKit -[NSWindow isZoomed]
constexpr double kZoomedTolerance = 10.0;

//@re D AppKit -[NSWindow _zoomToScreen:isMoveToiPad:]
constexpr double kInset = 20.0;

//@re D AppKit -[NSResizeMoveHelper animateStep:]
constexpr double kSnapBias = 0.01;

//@re D AppKit -[NSResizeMoveHelper animateStep:]
constexpr double kSnapReach = 0.125;

//@own: the direction of a click that arrives while a zoom runs, which the note does not state: the click reverses the zoom, back to the saved frame or on to the standard one
ZoomController::Phase ReversedPhase(ZoomController::Phase phase) {
    return phase == ZoomController::Phase::In ? ZoomController::Phase::Out : ZoomController::Phase::In;
}

} // namespace

//@re D AppKit +[NSMoveHelper _windowAnimationVelocity]
double ZoomAnimationVelocity() {
    return kVelocityNumerator / kDefaultResizeTime;
}

//@re D AppKit -[NSWindow animationResizeTime:]
double ZoomAnimationDuration(const Rect& from, const Rect& to) {
    const double distance = std::max({std::fabs(to.x - from.x), std::fabs(to.y - from.y), std::fabs(to.width - from.width),
                                      std::fabs(to.height - from.height)});
    if (distance <= 0.0) return 0.0;
    return std::min(kLongestDuration, std::log(distance / kDistanceUnit + 1.0) * kDurationScale / ZoomAnimationVelocity());
}

//@re D AppKit -[NSResizeMoveHelper animateStep:]
double ZoomEase(double t) {
    const double s = std::sin(std::clamp(t, 0.0, 1.0) * kPi / 2.0);
    return std::clamp(s * s, 0.0, 1.0);
}

//@re D AppKit -[NSResizeMoveHelper animateStep:]
double ZoomSnapNearEdge(double v) {
    const double biased = v + kSnapBias;
    const double rounded = std::round(biased);
    return std::fabs(biased - rounded) <= kSnapReach ? rounded : std::floor(biased);
}

//@re D AppKit -[NSResizeMoveHelper animateStep:]
double ZoomSnapFarEdge(double v) {
    const double biased = v - kSnapBias;
    const double rounded = std::round(biased);
    return std::fabs(biased - rounded) <= kSnapReach ? rounded : std::ceil(biased);
}

//@re D AppKit -[NSResizeMoveHelper animateStep:]
Rect ZoomFrameAt(const Rect& from, const Rect& to, double eased) {
    const double nearX = from.x + (to.x - from.x) * eased;
    const double nearY = from.y + (to.y - from.y) * eased;
    const double farX = (from.x + from.width) + ((to.x + to.width) - (from.x + from.width)) * eased;
    const double farY = (from.y + from.height) + ((to.y + to.height) - (from.y + from.height)) * eased;
    const double left = ZoomSnapNearEdge(nearX);
    const double top = ZoomSnapNearEdge(nearY);
    return {left, top, ZoomSnapFarEdge(farX) - left, ZoomSnapFarEdge(farY) - top};
}

//@re D AppKit -[NSWindow isZoomed]
bool ZoomIsZoomed(const Rect& frame, const Rect& standard) {
    return std::fabs(frame.x - standard.x) <= kZoomedTolerance && std::fabs(frame.y - standard.y) <= kZoomedTolerance &&
           std::fabs(frame.width - standard.width) <= kZoomedTolerance && std::fabs(frame.height - standard.height) <= kZoomedTolerance;
}

//@re D AppKit -[NSWindow _zoomToScreen:isMoveToiPad:]
Rect ZoomOutFrame(const Rect& saved, const Rect& standard) {
    const bool empty = !(saved.width > 0.0 && saved.height > 0.0);
    if (empty || (saved.width == standard.width && saved.height == standard.height)) {
        return {standard.x, standard.y, standard.width - kInset, standard.height - kInset};
    }
    return saved;
}

//@re D AppKit -[NSWindow _zoomToScreen:isMoveToiPad:]
ZoomStep ZoomController::Begin(const Rect& current, const Rect& standard, bool maximized, const Rect& restore, bool animate,
                               double now) {
    if (Active()) {
        // The frame reached is where the reversed zoom starts; the saved frame and the standard one stay.
        const Phase phase = ReversedPhase(phase_);
        const Rect target = phase == Phase::In ? standard_ : ZoomOutFrame(saved_, standard_);
        return Start(phase, last_, target, false, true, now);
    }
    standard_ = standard;
    if (maximized || ZoomIsZoomed(current, standard)) {
        saved_ = restore;
        return Start(Phase::Out, current, ZoomOutFrame(saved_, standard), maximized, animate, now);
    }
    saved_ = current;
    return Start(Phase::In, current, standard, false, animate, now);
}

//@re D AppKit -[NSWindow setFrame:display:animate:]
ZoomStep ZoomController::Start(Phase phase, const Rect& from, const Rect& target, bool leaveMaximized, bool animate, double now) {
    const bool in = phase == Phase::In;
    duration_ = animate ? ZoomAnimationDuration(from, target) : 0.0;
    last_ = duration_ > 0.0 ? from : target;
    if (!(duration_ > 0.0)) {
        phase_ = Phase::Idle;
        return {target, leaveMaximized, in, !in, true};
    }
    phase_ = phase;
    from_ = from;
    target_ = target;
    start_ = now;
    return {from, leaveMaximized, false, true, false};
}

//@re D AppKit -[NSResizeMoveHelper animateStep:]
std::optional<ZoomStep> ZoomController::Step(double now) {
    if (phase_ == Phase::Idle) return std::nullopt;
    const double t = (now - start_) / duration_;
    if (t >= 1.0) {
        const bool in = phase_ == Phase::In;
        phase_ = Phase::Idle;
        last_ = target_;
        return ZoomStep{target_, false, in, !in, true};
    }
    last_ = ZoomFrameAt(from_, target_, ZoomEase(t));
    return ZoomStep{last_, false, false, true, false};
}

//@own: the zoom stops where it is, no frame follows
void ZoomController::Cancel() {
    phase_ = Phase::Idle;
}

} // namespace Glassier::Window
