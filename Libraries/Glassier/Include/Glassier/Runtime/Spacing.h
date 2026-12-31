#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <utility>

// SwiftUI's Spacing as SwiftUICore 26B131 keeps it: the minimum distances a view asks of its neighbours, one per
// (category, edge). Two views next to each other are kept apart by the largest sum over the categories both name on the
// facing edges; with no such category, by the larger of their default-category values; with none of those either, the
// caller's default (8, Spacing.defaultValue).
//
// Only the .distance case of Spacing.Value is carried. Its other two cases (topTextMetrics and bottomTextMetrics, the text
// metrics a Text view states) combine through a formula in Spacing._distance that is not ported: Glassier's Runtime has no
// Text view yet. That combination is the open seam `TextMetricsSpacing`.
namespace Glassier::Runtime {

enum class Axis : std::uint8_t { Horizontal = 0, Vertical = 1 };

enum class LayoutDirection : std::uint8_t { LeftToRight = 0, RightToLeft = 1 };

// AbsoluteEdge's raw values.
enum class AbsoluteEdge : std::uint8_t { Top = 0, Left = 1, Bottom = 2, Right = 3 };

// AbsoluteEdge.Set's bits.
struct AbsoluteEdgeSet {
    std::uint8_t bits = 0;
    bool Contains(AbsoluteEdge edge) const { return (bits >> static_cast<int>(edge)) & 1; }
};

// Edge.Set: some of a view's edges, relative to the layout's direction, joined with `|`.
struct EdgeSet {
    std::uint8_t bits = 0;
    static const EdgeSet Top, Leading, Bottom, Trailing;
    static const EdgeSet Horizontal, Vertical, All;
    constexpr operator std::uint8_t() const { return bits; }
    friend constexpr EdgeSet operator|(EdgeSet a, EdgeSet b) { return {static_cast<std::uint8_t>(a.bits | b.bits)}; }
};
inline constexpr EdgeSet EdgeSet::Top{1}, EdgeSet::Leading{2}, EdgeSet::Bottom{4}, EdgeSet::Trailing{8};
inline constexpr EdgeSet EdgeSet::Horizontal{2 | 8}, EdgeSet::Vertical{1 | 4}, EdgeSet::All{15};

// A spacing category. SwiftUI draws each from a process-wide counter (UniqueID); Glassier gives each its own number.
struct SpacingCategory {
    std::uint64_t id = 0;
    friend bool operator==(SpacingCategory, SpacingCategory) = default;
    friend auto operator<=>(SpacingCategory, SpacingCategory) = default;

    static SpacingCategory Default();
    static SpacingCategory EdgeBelowText();
    static SpacingCategory EdgeAboveText();
    static SpacingCategory EdgeLeftText();
    static SpacingCategory EdgeRightText();
    // A category of the caller's own, distinct from SwiftUI's.
    static SpacingCategory Make(std::uint64_t ownId);
};

class Spacing {
public:
    using Key = std::pair<SpacingCategory, AbsoluteEdge>;

    // Spacing.init(): the four text-edge categories, each at its edge with distance 0.
    static Spacing Leaf();
    // static Spacing.zero: the default category at every edge, 0.
    static Spacing Zero();
    // static Spacing.all(_:): the default category at every edge, `distance`.
    static Spacing All(double distance);
    // Spacing.init(minima:) with nothing in it.
    static Spacing Empty();

    void Set(SpacingCategory category, AbsoluteEdge edge, double distance) { minima_[{category, edge}] = distance; }
    std::optional<double> Find(SpacingCategory category, AbsoluteEdge edge) const;
    std::size_t Count() const { return minima_.size(); }
    const std::map<Key, double>& Minima() const { return minima_; }

    // Spacing.distanceToSuccessorView(along:layoutDirection:preferring:): the distance from this view to `next`, the view after
    // it along `axis`; nullopt when neither names anything the other can answer.
    std::optional<double> DistanceToSuccessorView(Axis axis, LayoutDirection direction, const Spacing& next) const;

    // Spacing.incorporate(_:of:): takes `other`'s values on `edges`, keeping the larger distance where both have a key.
    void Incorporate(AbsoluteEdgeSet edges, const Spacing& other);

private:
    std::optional<double> Distance(AbsoluteEdge from, AbsoluteEdge to, const Spacing& other) const;

    std::map<Key, double> minima_;
};

// AbsoluteEdge.Set.init(_:layoutDirection:).
AbsoluteEdgeSet ToAbsolute(std::uint8_t edgeSet, LayoutDirection direction);

// static Spacing.defaultValue, the distance used when two neighbours name nothing in common: (8, 8), its width for the
// horizontal axis and its height for the vertical.
double DefaultSpacing(Axis axis);

} // namespace Glassier::Runtime
