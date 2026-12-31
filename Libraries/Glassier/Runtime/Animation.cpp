#include <Glassier/Runtime/Animation.h>

#include <cmath>
#include <limits>

namespace Glassier::Runtime {

namespace {

thread_local const Transaction* g_transaction = nullptr;

} // namespace

// The words, with zeta the damping ratio of the bounce: (sign 2 pi sqrt(|1 - zeta^2|) / d, zeta 2 pi / d, 0, 1.0), sign -1 when
// zeta > 1. A bounce of -1 or below loads the pair (-2 pi, +inf) (0x191397190), a bounce of 0 the pair (2 pi, 1.0) (0x1913971a0);
// the products are taken as the vector multiply does, (sign * root, zeta * 2 pi), then divided by the duration.
//@re D SwiftUICore Spring.init(duration:bounce:)
SpringValue SpringValue::DurationBounce(double duration, double bounce) {
    constexpr double twoPi = Detail::kTwoPi;
    double sign;
    double zeta;
    if (bounce <= -1.0) {
        sign = -twoPi;
        zeta = std::numeric_limits<double>::infinity();
    } else if (bounce < 0.0) {
        zeta = 1.0 / (bounce + 1.0);
        sign = zeta > 1.0 ? -twoPi : twoPi;
    } else if (bounce == 0.0) {
        sign = twoPi;
        zeta = 1.0;
    } else {
        zeta = 1.0 - (bounce > 1.0 ? 1.0 : bounce);
        sign = zeta > 1.0 ? -twoPi : twoPi;
    }
    const double root = std::sqrt(std::fabs(1.0 - zeta * zeta));
    SpringValue s{};
    s.dampedFrequency = (sign * root) / duration;
    s.decayRate = (zeta * twoPi) / duration;
    s.third = 0.0;
    s.fourth = 1.0;
    return s;
}

// f0 >= 0: 1 + (f1 / 2) (-2 pi / sqrt(f0^2 + f1^2)) / pi; f0 < 0: 1 / ((f1 / 2) (2 pi / sqrt(f1^2 - f0^2)) / pi) - 1.
//@re D SwiftUICore Spring.bounce.getter
double SpringValue::Bounce() const {
    constexpr double twoPi = Detail::kTwoPi;
    constexpr double pi = 3.141592653589793; // 0x400921FB54442D18
    const double f0 = dampedFrequency;
    const double f1 = decayRate;
    const double half = f1 * 0.5;
    const double f1f1 = f1 * f1;
    const double f0f0 = f0 * f0;
    const double atLeastZero = ((half * (-twoPi / std::sqrt(f0f0 + f1f1))) / pi) + 1.0;
    const double belowZero = 1.0 / ((half * (twoPi / std::sqrt(f1f1 - f0f0))) / pi) + -1.0;
    return (f0 < 0.0) ? belowZero : atLeastZero; // FCSEL .. PL: an unordered compare takes the first
}

// DefaultAnimation's base for a macOS 27 deployment target: a fluid spring, response 0.5, damping fraction 1.0 (0x1913872B0).
//@re D SwiftUICore static Animation.default.getter
Animation Animation::Default() {
    Animation a = Spring(0.5, 1.0);
    a.default_ = true;
    return a;
}

//@re D SwiftUICore static Animation.spring(response:dampingFraction:blendDuration:)
Animation Animation::Spring(double response, double dampingFraction) {
    Animation a;
    a.spring_ = SpringParameters{response, dampingFraction};
    return a;
}

// Without a duration, 0.35 (0x191387280).
//@re D SwiftUICore static Animation.easeInOut(duration:)
Animation Animation::EaseInOut(double duration) {
    Animation a;
    a.duration_ = duration;
    return a;
}

//@re D SwiftUICore static Animation.timingCurve(_:_:_:_:duration:)
Animation Animation::TimingCurve(double c1x, double c1y, double c2x, double c2y, double duration) {
    Animation a = EaseInOut(duration);
    a.curve_ = TimingCubic::Through(c1x, c1y, c2x, c2y);
    return a;
}

//@own: Core Animation's easeIn, easeOut and linear by their control points
Animation Animation::EaseIn(double duration) { return TimingCurve(0.42, 0.0, 1.0, 1.0, duration); }
//@own: see above
Animation Animation::EaseOut(double duration) { return TimingCurve(0.0, 0.0, 0.58, 1.0, duration); }
//@own: see above
Animation Animation::Linear(double duration) { return TimingCurve(0.0, 0.0, 1.0, 1.0, duration); }

//@own: see the header
const SpringParameters& Animation::Parameters() const {
    static const SpringParameters otherwise = *Default().spring_;
    return spring_ ? *spring_ : otherwise;
}

// The damping fraction from the bounce (b <= -1: +inf; b < 0: 1 / (b + 1); b == 0: 1; else 1 - min(b, 1)), the response
// 2 pi / sqrt(f1^2 + f0 |f0|) (0x1908f3b1c..0x1908f3b6c). The box's blendDuration (+32) and third word (+40) are 0 on every path.
//@re D SwiftUICore static Animation.spring(_:blendDuration:)
Animation Animation::Spring(const SpringValue& spring) {
    const double b = spring.Bounce();
    const double one = 1.0;
    const double negative = one / (b + one);
    const double positive = one - (b > one ? one : b);
    double damping = b == 0.0 ? one : positive;
    damping = b < 0.0 ? negative : damping;
    damping = b <= -1.0 ? std::numeric_limits<double>::infinity() : damping;
    const double f0 = spring.dampedFrequency;
    const double f1 = spring.decayRate;
    const double magnitude = f0 < 0.0 ? -f0 : f0;
    const double response = Detail::kTwoPi / std::sqrt(f1 * f1 + f0 * magnitude);
    return Spring(response, damping);
}

// The transaction's animation is compared with Animation.default's box through the box's vtable +0x68 (read by its use; seam
// AnimationBoxEquality). DefaultAnimation is a box type of its own (SpringAnimation.md), so Glassier counts as Animation.default
// only the value Default() made, not a fluid spring of the same response and damping built otherwise.
//@own: the default animation is told by how it was made (seam AnimationBoxEquality)
bool Animation::IsDefault() const {
    return default_;
}

// The defaults when no settings override is set: Spring(duration: 0.5, bounce: 0.3), scale 0.4, base 0.1, limit 0.2
// (0x19054667c..0x1905466ac; the same spring in GlassContainerResolvedTransaction.updateValue).
//@re D SwiftUICore Resolver.adjustMatchedEntry
GlassContainerTransitionSettings GlassContainerTransitionSettings::Default() {
    return {SpringValue::DurationBounce(0.5, 0.3), 0.4, 0.1, 0.2};
}

//@re D SwiftUICore GlassContainerResolvedTransaction.updateValue
bool Transaction::AnimationIsDefault() const {
    return animation.Animates() && animation.IsDefault();
}

namespace Detail {

//@own: the transaction a state write is made in, kept per thread as SwiftUI keeps its current transaction
const Transaction* CurrentTransaction() {
    return g_transaction;
}

//@own: opens WithTransaction's scope
void PushTransaction(const Transaction* transaction) {
    g_transaction = transaction;
}

//@own: closes WithTransaction's scope
void PopTransaction(const Transaction* previous) {
    g_transaction = previous;
}

} // namespace Detail

} // namespace Glassier::Runtime
