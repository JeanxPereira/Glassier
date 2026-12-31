#include <Glassier/Runtime/AnimatedValue.h>

#include <algorithm>
#include <cmath>

namespace Glassier::Runtime {

//@own: Animation.spring(response:dampingFraction:) as a value's animation
ValueAnimation ValueAnimation::Spring(double response, double dampingFraction) {
    return {SpringParameters{response, dampingFraction}};
}

//@own: Animation.easeInOut(duration:) as a value's animation
ValueAnimation ValueAnimation::EaseInOut(double duration) {
    return {std::nullopt, duration, {}};
}

//@own: a cubic from its control points
TimingCubic TimingCubic::Through(double c1x, double c1y, double c2x, double c2y) {
    const double cx = 3.0 * c1x, bx = 3.0 * (c2x - c1x) - cx, cy = 3.0 * c1y, by = 3.0 * (c2y - c1y) - cy;
    return {1.0 - cx - bx, bx, cx, 1.0 - cy - by, by, cy};
}

// The parameter is solved by bisection past the rounding's 2^-20 (UnitCurve.CubicSolver's own steps are not read).
//@re D SwiftUICore BezierAnimation.fraction
double TimingCubic::At(double part) const {
    double low = 0.0, high = 1.0;
    for (int i = 0; i < 52; ++i) {
        const double s = (low + high) * 0.5;
        if (((ax * s + bx) * s + cx) * s < part) low = s;
        else high = s;
    }
    const double s = (low + high) * 0.5;
    return std::round(s * (cy + s * (by + ay * s)) * 1048576.0) / 1048576.0;
}

namespace {

//@own: a curve's y at a time over its duration
double CurveFraction(const TimingCubic& curve, double time, double duration) {
    if (!(duration > 0.0) || time > duration) return 1.0;
    return curve.At(std::max(time, 0.0) / duration);
}

} // namespace

// The cubic's coefficients are static Animation.easeInOut(duration:)'s (0x19111e8fc): x 0.52, -0.78, 1.26 and y -2, 3, 0, the curve
// (0.42, 0, 0.58, 1).
//@re D SwiftUICore static Animation.easeInOut(duration:)
double EaseInOutFraction(double time, double duration) { return CurveFraction({}, time, duration); }

//@re D SwiftUICore AnimatorState.combine
void AnimatedValue::SetTarget(double target, const ValueAnimation& animation) {
    if (target == target_) return;
    target_ = target;
    if (!animation.spring && !(animation.duration > 0.0)) {
        Jump(target);
        return;
    }
    const double total = target - from_;
    if (animation.spring && !entries_.empty() && entries_.back().spring && !entries_.back().finished) {
        Entry& last = entries_.back();
        last.animation = animation;
        last.total = total;
        last.spring->SetParameters(*animation.spring);
        return;
    }
    Entry entry;
    entry.animation = animation;
    entry.total = total;
    if (animation.spring) entry.spring.emplace(*animation.spring, 0.0);
    entries_.push_back(std::move(entry));
}

//@own: the value at once, every animation dropped
void AnimatedValue::Jump(double value) {
    entries_.clear();
    from_ = target_ = value_ = value;
}

//@re D SwiftUICore DefaultCombiningAnimation.animate
void AnimatedValue::Advance(double seconds) {
    if (entries_.empty()) return;
    double running = 0.0;
    bool moving = false;
    for (Entry& entry : entries_) {
        entry.elapsed += std::max(seconds, 0.0);
        if (!entry.finished) {
            const double interval = entry.total - running;
            double shown = interval;
            if (entry.spring) {
                entry.spring->Aim(interval);
                entry.spring->Advance(seconds);
                entry.finished = entry.spring->Settled();
                if (!entry.finished) shown = entry.spring->Value();
            } else {
                entry.finished = entry.elapsed > entry.animation.duration;
                if (!entry.finished) shown = interval * CurveFraction(entry.animation.curve, entry.elapsed, entry.animation.duration);
            }
            running += shown;
            moving = moving || !entry.finished;
        } else {
            running = entry.total;
        }
    }
    if (moving) {
        value_ = from_ + running;
    } else {
        Jump(target_);
    }
}

} // namespace Glassier::Runtime
