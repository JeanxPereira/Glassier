#include <Glassier/Runtime/SwiftUISpring.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace Glassier {

namespace {

// (a, b) of a damping ratio over a period: a = (zeta <= 1 ? 2 pi : -2 pi) sqrt(|1 - zeta^2|) / d, b = zeta 2 pi / d.
//@re D SwiftUICore sub_1908F12BC
SwiftUISpring Words(double period, double zeta) {
    const double tau = 2.0 * std::numbers::pi;
    SwiftUISpring s;
    s.a = (zeta <= 1.0 ? tau : -tau) * std::sqrt(std::abs(1.0 - zeta * zeta)) / period;
    s.b = zeta * tau / period;
    return s;
}

// value(target:initialVelocity:time:): the displacement from 0 toward d after T, from the initial velocity u0.
//@re D SwiftUICore sub_1908F1954
template <class V>
V Value(const SwiftUISpring& s, V d, V u0, double time) {
    const double T = time - s.delay;
    if (!(T > 0.0)) return V{};
    const double a = s.a, b = s.b;
    if (a > 0.0) {
        const double e = std::exp(-b * T), S = std::sin(a * T), C = std::cos(a * T);
        return d - (d * static_cast<V>(C) + (d * static_cast<V>(b) - u0) * static_cast<V>(S / a)) * static_cast<V>(e);
    }
    if (a == 0.0) {
        const double e = std::exp(-b * T);
        return d - (d + (d * static_cast<V>(b) - u0) * static_cast<V>(T)) * static_cast<V>(e);
    }
    const double r1 = std::exp((-a - b) * T), r2 = std::exp((a - b) * T);
    return d * static_cast<V>(((b - a) * r1 + (-a - b) * r2) / (2.0 * a) + 1.0) - u0 * static_cast<V>((r1 - r2) / (2.0 * a));
}

// velocity(target:initialVelocity:time:); the overdamped branch keeps the binary's `+ 1.0` (0x1908f2748).
//@re D SwiftUICore sub_1908F25FC
template <class V>
V Velocity(const SwiftUISpring& s, V d, V u0, double time) {
    const double T = time - s.delay;
    if (!(T > 0.0)) return u0;
    const double a = s.a, b = s.b;
    if (a > 0.0) {
        const double e = std::exp(-b * T), S = std::sin(a * T), C = std::cos(a * T);
        return d * static_cast<V>(e * (a * S + b * C)) + (d * static_cast<V>(b) - u0) * static_cast<V>(e * (b * S - a * C) / a);
    }
    if (a == 0.0) {
        const double e = std::exp(-b * T);
        return d * static_cast<V>(b * e) + (d * static_cast<V>(b) - u0) * static_cast<V>(e * (b * T - 1.0));
    }
    const double D11 = (-a - b) * std::exp((-a - b) * T), D10 = (a - b) * std::exp((a - b) * T);
    return d * static_cast<V>(((b - a) * D11 + (-a - b) * D10) / (2.0 * a) + 1.0) - u0 * static_cast<V>((D11 - D10) / (2.0 * a));
}

} // namespace

// zeta from the bounce: 1 - min(k, 1) when k >= 0, 1 / (k + 1) when -1 < k < 0, infinity when k <= -1.
//@re D SwiftUICore sub_1908F12BC
SwiftUISpring SwiftUISpring::DurationBounce(double duration, double bounce) {
    const double zeta = bounce >= 0.0 ? 1.0 - std::min(bounce, 1.0)
                                      : (bounce > -1.0 ? 1.0 / (bounce + 1.0) : std::numeric_limits<double>::infinity());
    return Words(duration, zeta);
}

//@re D SwiftUICore sub_1908F1F5C
SwiftUISpring SwiftUISpring::ResponseDampingRatio(double response, double dampingRatio) {
    return Words(response, dampingRatio);
}

//@re D SwiftUICore sub_1908F1954
double SpringValueAt(const SwiftUISpring& spring, double target, double velocity, double time) {
    return Value(spring, target, velocity, time);
}

//@re D SwiftUICore sub_1908F25FC
double SpringVelocityAt(const SwiftUISpring& spring, double target, double velocity, double time) {
    return Velocity(spring, target, velocity, time);
}

// Underdamped, from the envelope: ln((|d| + |b d - u0|) / epsilon) / b. Else looked for every 0.1 s: the first time it has been within
// epsilon for more than 1 s, counted from where it was the nearest.
//@re D SwiftUICore sub_1908F15F0
double SettlingDuration(const SwiftUISpring& spring, std::span<const double> target, std::span<const double> velocity, double epsilon) {
    const double b = spring.b;
    if (b == 0.0) return std::numeric_limits<double>::infinity();
    if (spring.a > 0.0) {
        double far = 0.0, fast = 0.0;
        for (std::size_t i = 0; i < target.size(); ++i) {
            const double v = target[i] * b - velocity[i];
            far += target[i] * target[i], fast += v * v;
        }
        return spring.delay + std::fmax(-std::log(epsilon / (std::sqrt(far) + std::sqrt(fast))) / b, 0.0);
    }
    double nearestAt = -1.0, nearest = std::numeric_limits<double>::infinity(), time = 0.0;
    for (int turn = 0; turn < 1024; ++turn, time += 0.1) {
        double left = 0.0;
        for (std::size_t i = 0; i < target.size(); ++i) {
            const double v = target[i] - Value(spring, target[i], velocity[i], time);
            left += v * v;
        }
        left = std::sqrt(left);
        if (!std::isfinite(left)) return 0.0;
        if (nearest >= epsilon) {
            if (left < nearest) nearestAt = time, nearest = left;
        } else if (left >= epsilon) {
            nearest = std::numeric_limits<double>::infinity();
        } else if (time - nearestAt > 1.0) {
            return spring.delay + nearestAt;
        }
    }
    return spring.delay;
}

// d = target - value; the new velocity and the step both from the old velocity; value += step.
//@re D SwiftUICore sub_1908F2A28
void SpringUpdate(float& value, float& velocity, float target, double dt, const SwiftUISpring& spring) {
    const float d = target - value;
    const float next = Velocity(spring, d, velocity, dt);
    value += Value(spring, d, velocity, dt);
    velocity = next;
}

} // namespace Glassier
