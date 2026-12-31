#include "GlassMatchedMotion.h"

#include <algorithm>
#include <cmath>

namespace Glassier::Components::GlassContainer {

//@own: an order to be carried out after a delay
void DelayedSpring::Order(const Runtime::SpringValue& spring, double delay, double target) {
    const Waiting order{delay, Runtime::Animation::Spring(spring).Parameters(), target};
    if (delay > 0.0) {
        orders_.insert(std::ranges::upper_bound(orders_, delay, {}, &Waiting::left), order);
        return;
    }
    spring_.SetParameters(order.spring);
    spring_.SetTarget(target);
}

// FluidSpringAnimation.shouldMerge with a SpringState.Delay: the spring keeps its target until the delay is over, then takes the order's with its
// position and velocity.
//@re D SwiftUICore FluidSpringAnimation.shouldMerge
void DelayedSpring::Advance(double seconds) {
    while (!orders_.empty() && orders_.front().left <= seconds) {
        const Waiting order = orders_.front();
        orders_.erase(orders_.begin());
        spring_.Advance(order.left);
        seconds -= order.left;
        for (Waiting& later : orders_) later.left -= order.left;
        spring_.SetParameters(order.spring);
        spring_.SetTarget(order.target);
    }
    for (Waiting& later : orders_) later.left -= seconds;
    spring_.Advance(seconds);
}

// The flag turns over, then: the rise at once, the blur at once for two of like areas, the fall of the height, that of the width, and the blur's end
// with the width's.
//@re D SwiftUICore ScalePulseModifier.animate()
void ScalePulse::Start(const ScalePulseSettings& settings, Point anchor, bool blurs) {
    settings_ = settings, anchor_ = anchor;
    Pair& up = pairs_[second_ ? 1 : 0];
    Pair& down = pairs_[second_ ? 0 : 1];
    second_ = !second_;
    for (DelayedSpring* one : {&up.x, &up.y, &down.x, &down.y, &blur_}) one->Clear();
    up.x.Order(settings.springs[0], 0.0, 1.0);
    up.y.Order(settings.springs[0], 0.0, 1.0);
    if (blurs) blur_.Order(settings.springs[3], 0.0, 1.0);
    down.y.Order(settings.springs[1], settings.constants[4], 0.0);
    down.x.Order(settings.springs[2], settings.constants[5], 0.0);
    blur_.Order(settings.springs[3], settings.constants[5], 0.0);
}

//@own: the pulse's clock
void ScalePulse::Advance(double seconds) {
    for (Pair& pair : pairs_) pair.x.Advance(seconds), pair.y.Advance(seconds);
    blur_.Advance(seconds);
}

//@own: whether nothing of the pulse is left to move
bool ScalePulse::Settled() const {
    return blur_.Settled() && std::ranges::all_of(pairs_, [](const Pair& pair) { return pair.x.Settled() && pair.y.Settled(); });
}

// Per axis M = min(sqrt((s + p) / s), sqrt(max)), and the product of the two progresses each taken from 1 / M to M.
//@re D SwiftUICore ScalePulseEffect.effectValue(size:)
Size ScalePulse::Scale(Size size) const {
    const auto along = [](double s, double most, double points, double a, double b) {
        const double m = s > 0.0 ? std::min(std::sqrt((s + points) / s), std::max(std::sqrt(most), 0.0)) : std::sqrt(most);
        const auto from = [m](double q) { return 1.0 / m + q * (m - 1.0 / m); };
        return from(a) * from(b);
    };
    const std::array<double, 7>& c = settings_.constants;
    if (Settled()) return {1.0, 1.0};
    return {along(size.width, c[0], c[2], pairs_[0].x.Value(), pairs_[1].x.Value()), along(size.height, c[1], c[3], pairs_[0].y.Value(), pairs_[1].y.Value())};
}

// Towards the distance after the first delay, back to nothing after the second.
//@re D SwiftUICore TranslationKickModifier.animate()
void TranslationKick::Start(const TranslationKickSettings& settings, Size distance) {
    x_.Clear(), y_.Clear();
    x_.Order(settings.springs[0], settings.constants[0], distance.width);
    y_.Order(settings.springs[0], settings.constants[0], distance.height);
    x_.Order(settings.springs[1], settings.constants[1], 0.0);
    y_.Order(settings.springs[1], settings.constants[1], 0.0);
}

//@own: the kick's clock
void TranslationKick::Advance(double seconds) { x_.Advance(seconds), y_.Advance(seconds); }

// Per axis: 0 when the source's centre is before the container's, 1 after it, else the middle. Either of the two bounds empty: the middle.
//@re D SwiftUICore GlassContainer.GeometryResult.transitionAnchor(containerSize:)
Point TransitionAnchor(const GeometryResult& result, const Rect& room) {
    const auto empty = [](const Rect& r) { return r.x == 0.0 && r.y == 0.0 && r.width == 0.0 && r.height == 0.0; };
    if (empty(result.a) || empty(result.b)) return {0.5, 0.5};
    const auto along = [](double centre, double middle) { return centre < middle ? 0.0 : centre > middle ? 1.0 : 0.5; };
    return {along(result.a.x + result.a.width * 0.5, room.x + room.width * 0.5), along(result.a.y + result.a.height * 0.5, room.y + room.height * 0.5)};
}

//@re D SwiftUICore Resolver.adjustMatchedEntry(_:sourceResult:isRemoval:)
bool LikeAreas(const GeometryResult& result) {
    const double a = result.a.width * result.a.height, b = result.b.width * result.b.height;
    const double least = std::min(a, b), most = std::max(a, b);
    return least == 0.0 || most / least < 3.0;
}

} // namespace Glassier::Components::GlassContainer
