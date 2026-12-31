#pragma once

#include <algorithm>
#include <cmath>

// The spring animation value SwiftUI's Animation.spring(response:dampingFraction:blendDuration:) builds:
// a FluidSpringAnimation, a fixed-step leapfrog integrator and not a closed form
// (Notes\SwiftUICore\SpringAnimation.md, "Integrator" and "Retarget of an interrupted animation").
// Every step has the length of the note's, so the value can lead the requested time by up to one step
// (there is no interpolation between steps); that is what SwiftUI shows too.
//
// Not carried, on purpose: the animation delay (the template's springs have none) and the response
// blend (`blendDuration` is 0 for every use here, so the effective response is the configured one and
// the smoothstep of step 3 never applies).
namespace Glassier::Runtime {

struct SpringParameters {
    double response;        // seconds, the undamped period
    double dampingFraction; // 1 is critical damping
};

// SwiftUI's Spring value as Spring.init(duration:bounce:) (SwiftUICore 0x1908f12bc) stores it: four words
// (Notes\SwiftUICore\GlassTransitionTiming26B131.md). Animation.spring(_:blendDuration:) turns it into the fluid spring above
// through Bounce() and the words (Animation::Spring(const SpringValue&)), so the response and damping fraction carry the round
// trip's rounding: Spring(duration: 0.5, bounce: 0.3) samples as response 0.5000000000000001, damping 0.7000000000000002.
struct SpringValue {
    double dampedFrequency; // 2 pi sqrt(|1 - zeta^2|) / duration, negative when overdamped
    double decayRate;       // zeta 2 pi / duration
    double third;           // 0 from every initializer read; what it is is seam SpringThirdWord
    double fourth;          // 1.0 from every initializer read

    static SpringValue DurationBounce(double duration, double bounce);
    double Bounce() const;
};

namespace Detail {

inline constexpr double kTwoPi = 6.283185307179586476925286766559;

//@re D SwiftUICore FluidSpringAnimation.animate
inline constexpr double kStiffnessCap = 44999.99999999999;

//@re D SwiftUICore FluidSpringAnimation.animate
inline constexpr double kStep = 0.0033333333333333335; // 1 / 300

//@re D SwiftUICore FluidSpringAnimation.animate
inline constexpr double kHalfStep = 1.0 / 600.0;

//@re D SwiftUICore FluidSpringAnimation.animate
inline constexpr double kLongGap = 1.0; // a gap above this between steps and the clock is cut to one 60 Hz frame

//@re D SwiftUICore FluidSpringAnimation.animate
inline constexpr double kFrameBack = 1.0 / 60.0;

//@re D SwiftUICore FluidSpringAnimation.animate
inline constexpr double kEndThreshold = 0.0036; // 0.06 ^ 2, against max(velocity ^ 2, acceleration ^ 2)

//@re D SwiftUICore FluidSpringAnimation.animate
inline constexpr double kEndDistanceFraction = 0.01; // of the target, squared in the displacement test

} // namespace Detail

//@re D SwiftUICore FluidSpringAnimation.animate
inline double Stiffness(const SpringParameters& p) {
    if (!(p.response > 0.0)) return Detail::kStiffnessCap; // infinity, then capped
    const double omega = Detail::kTwoPi / p.response;
    return std::min(omega * omega, Detail::kStiffnessCap);
}

//@re D SwiftUICore FluidSpringAnimation.animate
inline double Damping(const SpringParameters& p) {
    return p.dampingFraction * 2.0 * std::sqrt(Stiffness(p));
}

class Spring {
public:
    //@own: a spring at rest at `value`
    Spring(SpringParameters parameters, double value) : parameters_(parameters), x_(value), target_(value) {}

    //@re D SwiftUICore FluidSpringAnimation.shouldMerge
    void SetTarget(double target) {
        if (target == target_) return;
        target_ = target;
        // Merge: the clock of the integrator restarts at `now`; position, velocity and acceleration stay.
        last_ = now_;
        if (!active_) Begin();
    }

    // FluidSpringAnimation.animate takes the value it moves by at every call: an interval that changes while it runs (a later animation
    // over earlier ones, AnimatedValue.h) moves the target and nothing else.
    //@re D SwiftUICore FluidSpringAnimation.animate
    void Aim(double target) {
        if (target == target_) return;
        target_ = target;
        if (active_) return;
        last_ = now_;
        Begin();
    }

    //@own: puts the value on `value` at once with no velocity and makes it the target (an animation of nil)
    void Jump(double value) {
        x_ = value;
        target_ = value;
        u_ = 0.0;
        a_ = 0.0;
        active_ = false;
    }

    //@re D SwiftUICore FluidSpringAnimation.animate
    void Advance(double seconds) {
        if (!(seconds > 0.0)) return;
        now_ += seconds;
        if (!active_) return;
        const double k = Stiffness(parameters_);
        const double c = -Damping(parameters_);
        if (now_ - last_ > Detail::kLongGap) last_ = now_ - Detail::kFrameBack;
        int stepped = 0;
        while (last_ < now_) {
            // Leapfrog kick-drift-kick, relative to the target.
            const double v = a_ * Detail::kHalfStep + u_;
            x_ = x_ + v * Detail::kStep;
            a_ = c * v + k * (target_ - x_);
            u_ = v + a_ * Detail::kHalfStep;
            last_ = last_ + Detail::kStep;
            ++stepped;
        }
        if (TestsEnd(stepped) && EndRuleHolds()) {
            x_ = target_;
            u_ = 0.0;
            a_ = 0.0;
            active_ = false;
        }
    }

    //@own: the response and damping of the spring change at once (the reduce motion rule swaps them; blendDuration is 0, so no blend)
    void SetParameters(SpringParameters parameters) { parameters_ = parameters; }

    //@own: whether the value is on its target with no motion left
    bool Settled() const { return !active_; }

    double Value() const { return x_; }
    double Velocity() const { return u_; }
    double Target() const { return target_; }

private:
    // A fresh animation starts at rest: x is the starting value, u = 0, a = 0, last = start = the start time.
    //@re D SwiftUICore AnimationContext.resetSpringState(to:at:)
    void Begin() {
        u_ = 0.0;
        a_ = 0.0;
        active_ = true;
    }

    //@own: the end rule is tested only in a call that took a step; the note does not say what the first call of an animation sees, and a rest state (velocity and acceleration 0) would otherwise end a fade towards 0 before its first step
    bool TestsEnd(int stepped) const { return stepped > 0; }

    //@re D SwiftUICore FluidSpringAnimation.animate
    bool EndRuleHolds() const {
        const double m = std::max(u_ * u_, a_ * a_);
        const double band = target_ * Detail::kEndDistanceFraction;
        const double away = target_ - x_;
        return m <= Detail::kEndThreshold && (band * band <= 0.0 || band * band >= away * away);
    }

    SpringParameters parameters_;
    double x_;
    double target_;
    double u_ = 0.0;       // velocity
    double a_ = 0.0;       // acceleration
    double now_ = 0.0;     // the spring's own clock: the sum of every Advance
    double last_ = 0.0;    // the time the integrator has reached
    bool active_ = false;
};

} // namespace Glassier::Runtime
