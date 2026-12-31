#include <Glassier/Runtime/Spacing.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Glassier::Runtime {

namespace {

// SwiftUI draws each category's id from UniqueID.counter at run time; Glassier numbers SwiftUI's 1 to 5 and the caller's
// own from here up. Only their difference matters.
constexpr std::uint64_t kOwnBase = 0x10000;

} // namespace

//@re D SwiftUICore Spacing.Category.default
SpacingCategory SpacingCategory::Default() {
    return {1};
}

//@re D SwiftUICore Spacing.Category.edgeBelowText
SpacingCategory SpacingCategory::EdgeBelowText() {
    return {2};
}

//@re D SwiftUICore Spacing.Category.edgeAboveText
SpacingCategory SpacingCategory::EdgeAboveText() {
    return {3};
}

//@re D SwiftUICore Spacing.Category.edgeLeftText
SpacingCategory SpacingCategory::EdgeLeftText() {
    return {4};
}

//@re D SwiftUICore Spacing.Category.edgeRightText
SpacingCategory SpacingCategory::EdgeRightText() {
    return {5};
}

//@own: a caller's category, kept apart from SwiftUI's
SpacingCategory SpacingCategory::Make(std::uint64_t ownId) {
    return {kOwnBase + ownId};
}

//@re D SwiftUICore Spacing.init()
Spacing Spacing::Leaf() {
    Spacing s;
    s.Set(SpacingCategory::EdgeBelowText(), AbsoluteEdge::Top, 0.0);
    s.Set(SpacingCategory::EdgeAboveText(), AbsoluteEdge::Bottom, 0.0);
    s.Set(SpacingCategory::EdgeRightText(), AbsoluteEdge::Left, 0.0);
    s.Set(SpacingCategory::EdgeLeftText(), AbsoluteEdge::Right, 0.0);
    return s;
}

//@re D SwiftUICore static Spacing.zero
Spacing Spacing::Zero() {
    return All(0.0);
}

//@re D SwiftUICore static Spacing.all(_:)
Spacing Spacing::All(double distance) {
    Spacing s;
    s.Set(SpacingCategory::Default(), AbsoluteEdge::Left, distance);
    s.Set(SpacingCategory::Default(), AbsoluteEdge::Right, distance);
    s.Set(SpacingCategory::Default(), AbsoluteEdge::Top, distance);
    s.Set(SpacingCategory::Default(), AbsoluteEdge::Bottom, distance);
    return s;
}

//@re D SwiftUICore Spacing.init(minima:)
Spacing Spacing::Empty() {
    return Spacing{};
}

//@own: a lookup in the minima
std::optional<double> Spacing::Find(SpacingCategory category, AbsoluteEdge edge) const {
    auto it = minima_.find({category, edge});
    if (it == minima_.end()) return std::nullopt;
    return it->second;
}

//@re D SwiftUICore Spacing.distanceToSuccessorView(along:layoutDirection:preferring:)
std::optional<double> Spacing::DistanceToSuccessorView(Axis axis, LayoutDirection direction, const Spacing& next) const {
    // The edge of the view after (`after`) and the edge of this view (`before`) that face each other.
    const bool rightToLeft = direction != LayoutDirection::LeftToRight;
    const AbsoluteEdge before = axis != Axis::Horizontal ? AbsoluteEdge::Bottom : (rightToLeft ? AbsoluteEdge::Left : AbsoluteEdge::Right);
    const AbsoluteEdge after = axis != Axis::Horizontal ? AbsoluteEdge::Top : (rightToLeft ? AbsoluteEdge::Right : AbsoluteEdge::Left);
    // The walk goes over the smaller of the two.
    if (Count() >= next.Count()) return next.Distance(after, before, *this);
    return Distance(before, after, next);
}

//@re D SwiftUICore Spacing._distance(from:to:ofViewPreferring:)
std::optional<double> Spacing::Distance(AbsoluteEdge from, AbsoluteEdge to, const Spacing& other) const {
    std::optional<double> best;
    for (const auto& [key, value] : minima_) {
        if (key.first == SpacingCategory::Default() || key.second != from || other.Count() == 0) continue;
        const std::optional<double> facing = other.Find(key.first, to);
        if (!facing) continue;
        const double candidate = value + *facing; // .distance and .distance: the sum
        best = std::max(best.value_or(-std::numeric_limits<double>::infinity()), candidate);
    }
    if (best) return best;
    const std::optional<double> mine = Find(SpacingCategory::Default(), from);
    const std::optional<double> theirs = other.Find(SpacingCategory::Default(), to);
    if (!mine && !theirs) return std::nullopt;
    const double inf = std::numeric_limits<double>::infinity();
    return std::max(mine.value_or(-inf), theirs.value_or(-inf));
}

//@re D SwiftUICore Spacing.incorporate(_:of:)
void Spacing::Incorporate(AbsoluteEdgeSet edges, const Spacing& other) {
    for (const auto& [key, value] : other.minima_) {
        if (!edges.Contains(key.second)) continue;
        auto it = minima_.find(key);
        if (it == minima_.end()) {
            minima_.emplace(key, value);
        } else if (!(value < it->second)) {
            it->second = value;
        }
    }
}

//@re D SwiftUICore AbsoluteEdge.Set.init(_:layoutDirection:)
AbsoluteEdgeSet ToAbsolute(std::uint8_t edgeSet, LayoutDirection direction) {
    const bool rightToLeft = direction != LayoutDirection::LeftToRight;
    std::uint8_t bits = 0;
    if (edgeSet & EdgeSet::Leading) bits |= rightToLeft ? 8 : 2;
    if (edgeSet & EdgeSet::Trailing) bits |= rightToLeft ? 2 : 8;
    if (edgeSet & EdgeSet::Top) bits |= 1;
    if (edgeSet & EdgeSet::Bottom) bits |= 4;
    return {bits};
}

//@re D SwiftUICore static Spacing.defaultValue
double DefaultSpacing(Axis axis) {
    (void)axis; // the CGSize (8, 8) at 0x1eb718320: the same for both axes
    return 8.0;
}

} // namespace Glassier::Runtime
