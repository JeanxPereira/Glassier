// Addresses are UIKitCore's.
#include "PhoneSheet.h"

#include "PhoneControl.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Glassier::Components {

namespace {

// sheetSpringTimingParameters' damping and response, and the damping of the ones for a high speed.
constexpr double kResponse = 0.3441442326, kThrownDamping = 0.8;
// SheetSpeedThreshold (sub_18503C37C), and how far a sheet's speed takes it: 0.99's deceleration, in seconds.
constexpr double kThrow = 1000.0, kSlowest = 250.0, kGoesOn = 0.099;

// _UISheetPresentationMetrics: capsuleHeightThreshold, mediumSheetInset, capsuleSheetInset and topOffset, and minimumEdgeAttachedCornerRadii.
constexpr double kCapsule = 100.0, kInset = 8.0, kCapsuleInset = 28.0, kTopOffset = 10.0, kTopCorner = 38.0, kFootCorner = 20.0;
// How far a sheet under a tall one is from the sides, and its top from the tall one's (sub_1848D0D5C).
constexpr double kSideMargin = 16.0, kBehindOffset = 20.0;

// What lies between two values, of 0 to 1.
//@own: see above
double Between(double v, double from, double to) { return to == from ? (v >= to ? 1.0 : 0.0) : std::clamp((v - from) / (to - from), 0.0, 1.0); }

} // namespace

//@re D UIKitCore +[UISheetPresentationController _sheetSpringTimingParameters]
Runtime::Animation SheetSpring(bool fast) { return Runtime::Animation::Spring(kResponse, fast ? kThrownDamping : 1.0); }

// The places are told from the top down: a stop further down the list is lower, and away is under them all.
//@re D UIKitCore sub_18503C37C
SheetRelease ReleaseSheet(double height, double speed, const std::vector<SheetStop>& stops, bool dismisses) {
    const std::size_t last = dismisses ? stops.size() : stops.size() - 1;
    const auto at = [&](std::size_t i) { return i < stops.size() ? stops[i].height : 0.0; };
    const auto nearest = [&](double to) {
        std::size_t best = 0;
        for (std::size_t i = 1; i <= last; ++i)
            if (std::abs(at(i) - to) < std::abs(at(best) - to)) best = i;
        return best;
    };
    const bool thrown = std::abs(speed) >= kThrow;
    const std::size_t goes = nearest(height - (std::abs(speed) >= kSlowest ? speed * kGoesOn : 0.0));
    if (!thrown || goes != nearest(height)) return {goes, thrown};
    // It would stay at the one it is nearest to, though it is thrown from beyond it: the next one on the way then.
    const bool below = height <= at(goes), up = speed < 0.0;
    if (below == up) return {goes, true};
    return {up ? (goes > 0 ? goes - 1 : 0) : std::min(goes + 1, last), true};
}

// A stop of no more than a capsule's height is over the home indicator's room, a taller one goes on under it.
//@re D UIKitCore sub_186292A08
std::vector<SheetStop> SheetStops(const std::vector<PresentationDetent>& detents, const SheetScreen& screen) {
    const double tallest = std::max(screen.size.height - screen.safeArea.top - screen.safeArea.bottom, 0.0);
    std::vector<SheetStop> stops;
    for (const PresentationDetent& detent : detents.empty() ? std::vector{PresentationDetent::Large()} : detents) {
        double height = tallest;
        switch (detent.kind) {
        case PresentationDetent::Kind::Medium: height = tallest * (screen.size.height <= 568.0 ? 0.63 : 0.56); break;
        case PresentationDetent::Kind::Fraction: height = tallest * detent.value; break;
        case PresentationDetent::Kind::Height: height = detent.value; break;
        case PresentationDetent::Kind::Large: break;
        }
        height = std::clamp(height, 0.0, tallest);
        stops.push_back({detent, height <= kCapsule ? height : height + screen.safeArea.bottom});
    }
    std::ranges::stable_sort(stops, std::ranges::greater{}, &SheetStop::height);
    const auto again = std::ranges::unique(stops, {}, &SheetStop::height);
    stops.erase(again.begin(), again.end());
    return stops;
}

// The rules SheetLayoutAttributes has for the frame (sub_1862950BC), the transform (sub_18629B684), the corners (sub_186297578), the dimming
// (sub_18629C218) and the ground (sub_18629D1EC) of a sheet at the foot of a narrow screen.
//@re D UIKitCore sub_18629B684
SheetPlace PlaceSheetAt(double height, const std::vector<SheetStop>& stops, std::size_t undimmed, std::optional<double> cornerRadius, double depth, const SheetScreen& screen) {
    const double tall = screen.size.height, wide = screen.size.width, top = screen.safeArea.top, lowest = stops.back().height, radius = screen.cornerRadius;
    SheetPlace place;
    // Under its lowest stop it goes down as it is; over it its foot stays.
    place.frame = {0.0, tall - height, wide, std::max(height, lowest)};
    // What a number of each stop is between two of them.
    const auto along = [&](const auto& of) {
        if (height >= stops.front().height) return of(stops.front().height);
        for (std::size_t i = 1; i < stops.size(); ++i)
            if (height >= stops[i].height) return std::lerp(of(stops[i].height), of(stops[i - 1].height), Between(height, stops[i].height, stops[i - 1].height));
        return of(lowest);
    };
    const bool reaches = std::round(tall - stops.front().height) <= std::round(top + kTopOffset);
    const double full = !reaches ? 0.0 : stops.size() == 1 ? 1.0 : Between(height, stops[1].height, stops[0].height);
    place.tallness = !reaches ? 0.0 : Between(height, stops.size() > 1 ? stops[1].height : 0.0, stops[0].height);
    place.solid = full > 0.5;
    const double capsule = along([](double at) { return at > kCapsule ? 0.0 : 1.0; });
    if (wide > 0.0) {
        const double inset = std::lerp((1.0 - full) * kInset, kCapsuleInset, capsule), less = inset / (wide * 0.5);
        const double across = less * wide * 0.5, along = less * place.frame.height * 0.5;
        place.scale = std::clamp(1.0 - less, 0.0, 1.0), place.down = -((across - along) + std::max(inset - across, 0.0));
    }
    if (depth > 0.0 && wide > 0.0) {
        const double fullHeight = tall - top, back = (1.0 - std::pow(0.5, std::min(depth, 1.0))) / 0.5;
        const double scale = std::max(1.0 - 2.0 * kSideMargin * back / wide, 1.0 - 2.0 * kBehindOffset * back / fullHeight);
        const double rise = (1.0 - scale) * place.frame.height * 0.5 + (1.0 - scale) * (place.frame.y - top) + back * kBehindOffset * std::clamp(2.0 - depth, 0.0, 1.0) - kTopOffset * std::clamp(depth, 0.0, 1.0);
        place.scale = scale, place.down = -rise;
    }
    const auto above = [&](double at) { return at <= kCapsule ? at * 0.5 : at >= tall - top ? std::max(kTopCorner, radius - top) : kTopCorner; };
    const auto under = [&](double at) { return at <= kCapsule ? at * 0.5 : reaches && at >= stops.front().height ? radius : std::max(kFootCorner, radius - kInset); };
    const double upper = cornerRadius ? *cornerRadius : along(above), lower = cornerRadius ? *cornerRadius : along(under);
    place.corners = {upper, upper, lower, lower};
    // The lowest of those that dim is the one over the tallest that does not.
    const std::size_t dims = std::min(undimmed, stops.size());
    place.dimming = dims == 0 ? 0.0 : Between(height, dims < stops.size() ? stops[dims].height : 0.0, stops[dims - 1].height);
    return place;
}

// The room a pull has past the tallest is what is between it and the top of the tallest there is, and under the shortest a quarter of that one.
//@re D UIKitCore sub_186294BEC
double SheetPulled(double asked, const std::vector<SheetStop>& stops, bool dismisses, const SheetScreen& screen) {
    const double fullHeight = screen.size.height - screen.safeArea.top, most = stops.front().height, least = stops.back().height;
    if (asked > most) return RubberBand(asked, 0.0, most, std::clamp(fullHeight - most, 0.0, 100.0));
    return dismisses ? std::max(asked, 0.0) : RubberBand(asked, least, most, std::clamp(0.25 * fullHeight, 0.0, 200.0));
}

//@own: as the one below it, at a time of its own
void SheetDrag::Begin(double height, double now) { *this = {}, held_ = true, asked_ = height, velocity_.Add({}, now); }

//@own: the finger's way from where it began
double SheetDrag::Move(double down, double now) {
    gone_ += down, asked_ -= down;
    velocity_.Add({0.0, gone_}, now);
    return asked_;
}

//@own: the samples' own
double SheetDrag::Speed() const { return velocity_.Velocity().y; }

} // namespace Glassier::Components
