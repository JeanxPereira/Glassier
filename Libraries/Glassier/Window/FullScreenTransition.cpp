#include <Glassier/Window/FullScreenTransition.h>

#include <algorithm>
#include <cmath>

namespace Glassier::Window {

namespace {

//@own: a snapshot's shadow delta in AppKit's terms: half the growth on each axis, rounded up, and the offset of the snapshot's centre from the frame's (down positive)
struct ShadowDelta {
    double width = 0.0, height = 0.0, dx = 0.0, dy = 0.0;
};

//@re D AppKit -[_NSEnterFullScreenTransitionController _updateShadowDeltaRect:forFrame:basedOnImage:]
ShadowDelta DeltaOf(const Margins& m) {
    // size = ceil((image - frame) / 2); origin = the shadow's offset from the frame.
    return {std::ceil((m.left + m.right) / 2.0), std::ceil((m.top + m.bottom) / 2.0), (m.right - m.left) / 2.0, (m.bottom - m.top) / 2.0};
}

//@own: a frame grown by its margins, the rectangle of a snapshot that holds the shadow
Rect Grown(const Rect& r, const Margins& m) {
    return {r.x - m.left, r.y - m.top, r.width + m.left + m.right, r.height + m.top + m.bottom};
}

//@re D AppKit -[_NSFullScreenTransitionOverlayWindow startEnterFullScreenAnimationWithDuration:reduced:cornerRadii:completionHandler:]
Rect GrownByScaledDelta(const Rect& target, const ShadowDelta& delta, Size snapshot) {
    // The delta scales by target / (snapshot - 2 delta), each part rounded; a degenerate snapshot keeps the delta as it is. The rect
    // is grown by the delta and moved by its offset.
    double w = delta.width, h = delta.height, dx = delta.dx, dy = delta.dy;
    const double sw = snapshot.width - 2.0 * delta.width, sh = snapshot.height - 2.0 * delta.height;
    if (sw > 1.0 && sh > 1.0) {
        const double kx = target.width / sw, ky = target.height / sh;
        w = std::round(w * kx);
        h = std::round(h * ky);
        dx = std::round(dx * kx);
        dy = std::round(dy * ky);
    }
    return {target.x - w + dx, target.y - h + dy, target.width + 2.0 * w, target.height + 2.0 * h};
}

//@own: a rectangle part of the way from one to another
Rect Lerp(const Rect& a, const Rect& b, double p) {
    return {a.x + (b.x - a.x) * p, a.y + (b.y - a.y) * p, a.width + (b.width - a.width) * p, a.height + (b.height - a.height) * p};
}

} // namespace

//@re D QuartzCore CA::Render::TimingFunction::evaluate
double EvaluateTimingCurve(const TimingCurve& curve, double x, double epsilon) {
    const double cx = curve.x1 * 3.0;
    const double bx = (curve.x2 - curve.x1) * 3.0 - cx;
    const double ax = 1.0 - (curve.x2 - curve.x1) * 3.0;
    double s = x;
    bool solved = false;
    for (int i = 0; i < 8; ++i) {
        const double error = ((ax * s + bx) * s + cx) * s - x;
        if (std::abs(error) < epsilon) {
            solved = true;
            break;
        }
        const double slope = (3.0 * ax * s + 2.0 * bx) * s + cx;
        if (std::abs(slope) < 0.000001) break;
        s -= error / slope;
    }
    if (!solved) {
        // Bisection on [0, 1] from x, for at most 1024 steps; outside [0, 1] the parameter is clamped.
        if (x < 0.0) {
            s = 0.0;
        } else if (x > 1.0) {
            s = 1.0;
        } else {
            double lo = 0.0, hi = 1.0;
            s = x;
            for (int i = 0; i < 1024 && lo < hi; ++i) {
                const double error = ((ax * s + bx) * s + cx) * s - x;
                if (std::abs(error) < epsilon) break;
                if (error >= 0.0) hi = s; else lo = s;
                s = lo + (hi - lo) * 0.5;
            }
        }
    }
    const double cy = curve.y1 * 3.0;
    const double by = (curve.y2 - curve.y1) * 3.0 - cy;
    const double ay = 1.0 - (curve.y2 - curve.y1) * 3.0;
    return ((ay * s + by) * s + cy) * s;
}

//@re D AppKit -[_NSFullScreenTransitionOverlayWindow positionLayersForEnter:reduced:]
FullScreenTransition::FullScreenTransition(bool enter, bool reduced, Rect from, Margins fromShadow, Rect to, Margins toShadow,
                                           double duration)
    : enter_(enter), reduced_(reduced), duration_(duration) {
    // The before snapshot starts as the window was, shadow included; the after snapshot ends as the window will be, shadow included
    // (_adjustedWindowEndFrame). Reduced, both stay where they end. Not reduced, the before snapshot ends at the new frame grown by
    // its own delta scaled to it, and the after snapshot starts at the old frame grown by the after delta scaled to the old frame
    // (adjustedStartFrame: the before snapshot inset by its delta).
    const Rect beforeSnapshot = Grown(from, fromShadow);
    const Rect afterSnapshot = Grown(to, toShadow);
    beforeStart_ = beforeSnapshot;
    afterEnd_ = afterSnapshot;
    if (reduced) {
        beforeEnd_ = beforeSnapshot;
        afterStart_ = afterSnapshot;
        return;
    }
    beforeEnd_ = GrownByScaledDelta(to, DeltaOf(fromShadow), {beforeSnapshot.width, beforeSnapshot.height});
    afterStart_ = GrownByScaledDelta(from, DeltaOf(toShadow), {afterSnapshot.width, afterSnapshot.height});
}

//@re D AppKit -[_NSFullScreenTransitionOverlayWindow startEnterFullScreenAnimationWithDuration:reduced:cornerRadii:completionHandler:]
TransitionFrame FullScreenTransition::At(double seconds) const {
    // Not reduced: frames on (0.25, 0, 0, 1) over D, the after opacity on (0, 1, 1, 1) over D / 2, the after snapshot on top.
    // Reduced: linear over D, the before opacity to 0 and the after to 1, the after snapshot below. CA's epsilon is 0.001 / duration.
    const double t = std::clamp(seconds, 0.0, duration_);
    TransitionFrame frame;
    if (reduced_) {
        const double p = duration_ > 0.0 ? t / duration_ : 1.0;
        frame.before = {beforeStart_, 1.0 - p};
        frame.after = {afterEnd_, p};
        frame.afterBelow = true;
        return frame;
    }
    const double p = duration_ > 0.0 ? EvaluateTimingCurve({0.25, 0.0, 0.0, 1.0}, t / duration_, 0.001 / duration_) : 1.0;
    const double half = duration_ * 0.5;
    const double fade = half > 0.0 ? EvaluateTimingCurve({0.0, 1.0, 1.0, 1.0}, std::min(t / half, 1.0), 0.001 / half) : 1.0;
    frame.before = {Lerp(beforeStart_, beforeEnd_, p), 1.0};
    frame.after = {Lerp(afterStart_, afterEnd_, p), fade};
    return frame;
}

//@own: the transition is over once its duration has passed
bool FullScreenTransition::Done(double seconds) const {
    return seconds >= duration_;
}

} // namespace Glassier::Window
