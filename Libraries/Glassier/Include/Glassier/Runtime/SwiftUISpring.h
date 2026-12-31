#pragma once

// SwiftUI's `Spring` and its `update(value:velocity:target:deltaTime:)`, the closed form a caller steps by its own frame time
// (SwiftUICore 0x1908f12bc..0x1908f2a28 on 26B131). Not Runtime/Spring.h's: that one is
// AppKit's fluid spring, integrated at 1/300 s.
//
// The state is a Float; every coefficient is a Double rounded to a Float before it multiplies (Float's VectorArithmetic
// `scale(by:)`).

#include <span>

namespace Glassier {

struct SwiftUISpring {
    double a = 0;     // the signed damped angular frequency: > 0 underdamped, 0 critical, < 0 overdamped
    double b = 0;     // the decay rate, zeta omega0
    double delay = 0; // 0 from every initialiser
    double mass = 1;

    static SwiftUISpring DurationBounce(double duration, double bounce);
    static SwiftUISpring ResponseDampingRatio(double response, double dampingRatio);
};

// value(target:initialVelocity:time:) and velocity(target:initialVelocity:time:) of a Double: how far from 0 toward `target`, and how fast.
double SpringValueAt(const SwiftUISpring& spring, double target, double velocity, double time);
double SpringVelocityAt(const SwiftUISpring& spring, double target, double velocity, double time);
// settlingDuration(target:initialVelocity:epsilon:) of a value of several numbers: when all of it is within `epsilon` of the target.
double SettlingDuration(const SwiftUISpring& spring, std::span<const double> target, std::span<const double> velocity, double epsilon);

// One step of `dt` seconds toward `target` (a no-op while dt is not past the delay).
void SpringUpdate(float& value, float& velocity, float target, double dt, const SwiftUISpring& spring);

} // namespace Glassier
