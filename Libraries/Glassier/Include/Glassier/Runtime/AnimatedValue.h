#pragma once

#include <Glassier/Runtime/Spring.h>

#include <optional>
#include <vector>

// A value SwiftUI animates with more than one animation at a time (SwiftUICore 26B131, Notes\DesignLibrary\GlassSwitch.md): the
// animation a change is made with, and the value the animations running on it show together.
namespace Glassier::Runtime {

// A timing curve from (0, 0) to (1, 1) as its two cubics' coefficients, ((a s + b) s + c) s for each axis. The default is easeInOut's.
struct TimingCubic {
    double ax = 0.52, bx = -0.78, cx = 1.26;
    double ay = -2.0, by = 3.0, cy = 0.0;
    // By its two control points, as CSS and Core Animation tell one.
    static TimingCubic Through(double c1x, double c1y, double c2x, double c2y);
    double At(double part) const;   // its y at an x of 0 to 1, rounded to 2^-20 as BezierAnimation rounds it
    bool operator==(const TimingCubic&) const = default;
};

// An animation of one value: a fluid spring, or a curve over a duration.
struct ValueAnimation {
    std::optional<SpringParameters> spring;
    double duration = 0.0;   // the curve's, without a spring; 0 changes at once
    TimingCubic curve = {};

    static ValueAnimation Spring(double response, double dampingFraction);
    static ValueAnimation EaseInOut(double duration);
};

// easeInOut's y at a time over its duration, 0 to 1.
double EaseInOutFraction(double time, double duration);

class AnimatedValue {
public:
    explicit AnimatedValue(double value) : from_(value), target_(value), value_(value) {}

    // A change made with `animation`: it starts from what the ones still running show. A spring after a running spring takes its
    // place with its motion kept.
    void SetTarget(double target, const ValueAnimation& animation);
    void Jump(double value);
    void Advance(double seconds);

    double Value() const { return value_; }
    double Target() const { return target_; }
    bool Settled() const { return entries_.empty(); }

private:
    struct Entry {
        ValueAnimation animation;
        double total = 0.0;             // the target less from_
        double elapsed = 0.0;
        bool finished = false;
        std::optional<Spring> spring;   // its value runs from 0 to the entry's interval
    };
    double from_, target_, value_;
    std::vector<Entry> entries_;
};

} // namespace Glassier::Runtime
