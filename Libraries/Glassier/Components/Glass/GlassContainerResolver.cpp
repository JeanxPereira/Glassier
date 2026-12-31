#include <Glassier/Components/GlassContainer.h>

#include <cmath>
#include <limits>
#include <stdexcept>

// The resolver's functions (Glassier-Evidence Notes\SwiftUICore\GlassMatching26B131.md, GlassMaterialize26B131.md,
// GlassTransitionTiming26B131.md, GlassBridge26B131.md, GlassAppearanceBlur26B131.md). resolvedDistance, effectValue, advance,
// resolvedSmoothness and kickDistance are judged (Tools\Glass\GlassContainerCases.py); the rest is written from the reading.
namespace Glassier::Components::GlassContainer {

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

// The snap of a gap to the pixel grid: FRINTA when the pixel length is 1, else pixelLength * FRINTA(gap / pixelLength).
//@re D SwiftUICore GlassContainerGeometryElement.resolvedDistance(from:to:pixelLength:)
double Snap(double gap, double pixelLength) {
    if (pixelLength == 1.0) return std::round(gap);
    return pixelLength * std::round(gap / pixelLength);
}

// (t1 then t2): (a2, b2) * a + (c2, d2) * b fused (FMUL then FMLA), likewise c, d; (tx2, ty2) + the fused tx, ty.
//@re D CoreGraphics CGAffineTransformConcat
std::array<double, 6> Concat(const std::array<double, 6>& t1, const std::array<double, 6>& t2) {
    const double a = std::fma(t2[0], t1[0], t2[2] * t1[1]);
    const double b = std::fma(t2[1], t1[0], t2[3] * t1[1]);
    const double c = std::fma(t2[0], t1[2], t2[2] * t1[3]);
    const double d = std::fma(t2[1], t1[2], t2[3] * t1[3]);
    const double tx = t2[4] + std::fma(t2[0], t1[4], t2[2] * t1[5]);
    const double ty = t2[5] + std::fma(t2[1], t1[4], t2[3] * t1[5]);
    return {a, b, c, d, tx, ty};
}

// translation(-(w ax), -(h ay)), then scale(sx, sy), then translation(w ax, h ay); the projection's third column (0, 0, 1). A zero
// scale is replaced by CGFloat.leastNonzeroScaleFactor, whose value is unread (seam LeastNonzeroScaleFactor): the container's
// scales are 1 + f (t - 1) with t >= 1, never 0.
//@re D SwiftUICore _ScaleEffect.effectValue(size:)
std::array<double, 9> ScaleEffectValue(double sx, double sy, double ax, double ay, Size size) {
    const std::array<double, 6> toAnchor{1.0, 0.0, 0.0, 1.0, -(size.width * ax), -(size.height * ay)};
    const std::array<double, 6> scale{sx, 0.0, 0.0, sy, 0.0, 0.0};
    const std::array<double, 6> back{1.0, 0.0, 0.0, 1.0, size.width * ax, size.height * ay};
    const std::array<double, 6> m = Concat(Concat(toAnchor, scale), back);
    return {m[0], m[1], 0.0, m[2], m[3], 0.0, m[4], m[5], 1.0};
}

//@own: the first explicit id among an entry's items, which supportsMatching(to:) compares
const std::optional<Runtime::GlassEffectIdentity>* FirstExplicit(const Entry& entry) {
    for (const Item& item : entry.items)
        if (item.explicitID) return &item.explicitID;
    return nullptr;
}

//@own: Entry.contains(item:) is unread (seam ContainsItem): an item of the entry with the same implicit identity and explicit id
bool ContainsItem(const Entry& entry, const Item& item) {
    for (const Item& mine : entry.items)
        if (mine.implicitID == item.implicitID && mine.explicitID == item.explicitID) return true;
    return false;
}

} // namespace

// Null: (0, 0). The origin and size along the axis, e = o + s; (min, max) when min <= max, else (0, 0).
//@re D SwiftUICore CGRect.subscript.getter(Axis)
std::pair<double, double> RectAxisRange(Rect r, int axis) {
    if (RectIsNull(r)) return {0.0, 0.0};
    const double o = axis == 0 ? r.x : r.y;
    const double s = axis == 0 ? r.width : r.height;
    const double e = o + s;
    const double lo = e < o ? e : o;
    const double hi = o <= e ? e : o;
    if (lo <= hi) return {lo, hi};
    return {0.0, 0.0};
}

// The ranges overlap (max of the lows below min of the highs): 0. Else the least of |self.min - other.min|,
// |self.min - other.max|, |self.max - other.min|, |self.max - other.max| (strictly less replaces).
//@re D SwiftUICore CGRect.minDistance(to:in:)
double RectMinDistance(Rect self, Rect other, int axis) {
    const auto [oLo, oHi] = RectAxisRange(other, axis);
    const auto [sLo, sHi] = RectAxisRange(self, axis);
    const double lo = oLo <= sLo ? sLo : oLo;
    const double hi = sHi < oHi ? sHi : oHi;
    if (lo < hi) return 0.0;
    const double sMin = axis == 0 ? RectGetMinX(self) : RectGetMinY(self);
    const double sMax = axis == 0 ? RectGetMaxX(self) : RectGetMaxY(self);
    const double oMin = axis == 0 ? RectGetMinX(other) : RectGetMinY(other);
    const double oMax = axis == 0 ? RectGetMaxX(other) : RectGetMaxY(other);
    double m = std::fabs(sMin - oMin);
    const double d2 = std::fabs(sMin - oMax);
    const double d3 = std::fabs(sMax - oMin);
    const double d4 = std::fabs(sMax - oMax);
    m = d2 < m ? d2 : m;
    m = d3 < m ? d3 : m;
    m = d4 < m ? d4 : m;
    return m;
}

// The centres' differences (x + |w| / 2); an axis whose difference is 0 or NaN takes |difference| as its gap, the other
// to.minDistance(to: from, in: axis) snapped to the pixel grid; sqrt(gy^2 + gx^2).
//@re D SwiftUICore GlassContainerGeometryElement.resolvedDistance(from:to:pixelLength:)
double ResolvedDistance(Rect from, Rect to, double pixelLength) {
    const double cxTo = to.x + RectGetWidth(to) * 0.5;
    const double cxFrom = from.x + RectGetWidth(from) * 0.5;
    const double dx = cxTo - cxFrom;
    const double cyTo = to.y + RectGetHeight(to) * 0.5;
    const double cyFrom = from.y + RectGetHeight(from) * 0.5;
    const double dy = cyTo - cyFrom;
    double gx;
    if (dx == 0.0 || std::isnan(dx)) gx = std::fabs(cxTo - cxFrom);
    else gx = Snap(RectMinDistance(to, from, 0), pixelLength);
    double gy;
    if (dy == 0.0 || std::isnan(dy)) gy = std::fabs(cyTo - cyFrom);
    else gy = Snap(RectMinDistance(to, from, 1), pixelLength);
    return std::sqrt(gy * gy + gx * gx);
}

// A and B the shape bounds (nil: +inf, flag, no offset); the distance; apart (the intersection null): flag and offset
// centre(B) - centre(A); overlapping: flag = min(area A, area B) * 0.5 > area(A intersect B). The offset is dropped when the
// context's default maximum distance is below the configured maximum (the smaller of the two, or the one set; an infinite one
// only when the default is finite).
//@re D SwiftUICore GlassContainer.Entry.geometryResult(to:context:)
GeometryResult EntryGeometryResult(const Entry& candidate, const Entry& target, const ResolverContext& context) {
    GeometryResult result;
    const std::optional<Rect> a = ShapeBounds(candidate);
    const std::optional<Rect> b = ShapeBounds(target);
    if (!a || !b) {
        result.distance = kInfinity;
        result.flag = true;
        return result;
    }
    result.a = *a;
    result.b = *b;
    result.distance = ResolvedDistance(*a, *b, context.pixelLength);
    const Rect i = RectIntersection(*a, *b);
    if (RectEqualToRect(i, RectNull())) {
        result.flag = true;
        const double cxB = b->x + RectGetWidth(*b) * 0.5;
        const double cyB = b->y + RectGetHeight(*b) * 0.5;
        const double cxA = a->x + RectGetWidth(*a) * 0.5;
        const double cyA = a->y + RectGetHeight(*a) * 0.5;
        result.offset = Size{cxB - cxA, cyB - cyA};
    } else {
        const double areaA = a->width * a->height;
        const double areaB = b->width * b->height;
        const double least = areaB < areaA ? areaB : areaA;
        result.flag = least * 0.5 > i.width * i.height;
        return result;
    }
    const std::optional<MatchedGeometryConfiguration> mine = MatchedConfig(candidate);
    const std::optional<MatchedGeometryConfiguration> theirs = MatchedConfig(target);
    const std::optional<double> m1 = mine ? mine->MaxDistance() : std::nullopt;
    const std::optional<double> m2 = theirs ? theirs->MaxDistance() : std::nullopt;
    if (!m1 && !m2) return result;
    double limit;
    if (!m1) {
        limit = *m2;
        if (limit == kInfinity) {
            if (context.defaultMaxDistance != kInfinity) result.offset.reset();
            return result;
        }
    } else if (!m2) {
        limit = *m1;
    } else {
        limit = *m1 <= *m2 ? *m1 : *m2;
    }
    if (context.defaultMaxDistance < limit) result.offset.reset();
    return result;
}

// Enabled, a matched configuration, the identity flag 0x20000 clear in the set word (+72). The role 0x8000000000000008 and a mix
// variant that is identity do not occur in Glassier's glasses.
//@re D SwiftUICore GlassContainer.Entry.supportsMatching.getter
bool SupportsMatching(const Entry& entry) {
    if (!entry.isEnabled) return false;
    if (!MatchedConfig(entry)) return false;
    if ((entry.glass.setOptions & kIdentityOption) != 0) return false;
    return true;
}

// The first explicit id of each: both in one namespace, or neither (the ids themselves are not compared). Then the configurations'
// group ids: without allowGlassContainerMatchingGroups, two set ones (2 and above) must be equal; with it, nil ones compare too.
//@re D SwiftUICore GlassContainer.Entry.supportsMatching(to:context:)
bool SupportsMatching(const Entry& target, const Entry& candidate, const ResolverContext& context) {
    const auto* e1 = FirstExplicit(target);
    const auto* e2 = FirstExplicit(candidate);
    if (e1 && e2) {
        if (!((*e1)->ns == (*e2)->ns)) return false;
    } else if (e1 || e2) {
        return false;
    }
    const std::optional<MatchedGeometryConfiguration> c1 = MatchedConfig(target);
    const std::optional<MatchedGeometryConfiguration> c2 = MatchedConfig(candidate);
    if (!c1 || !c2) return false;
    if (context.allowMatchingGroups) return c1->groupID == c2->groupID;
    if (c1->groupID >= 2 && c2->groupID >= 2) return c1->groupID == c2->groupID;
    return true;
}

// The target must support matching; per candidate that supports it and matches it: the maximum distance (the smaller of the two
// configurations', the one set, else the context's default), the geometry, the 3x area rule when the flag is set (skip when
// min(a, b) != 0, max / min >= 3 and the target's b >= a), and the closest kept (a tie replaces only by canOverride: seam
// CanOverride). With the closest within its maximum distance: that result; else hasCloseElement (seam HasCloseElement: none).
//@re D SwiftUICore RandomAccessCollection.sourceElement(target:otherElements:config:context:)
std::optional<SourceResult> SourceElement(const Entry& target, std::span<const Entry> candidates, const ResolverContext& context) {
    if (!SupportsMatching(target)) return std::nullopt;
    const std::optional<MatchedGeometryConfiguration> mine = MatchedConfig(target);
    std::optional<SourceResult> best;
    bool bestWithin = false;
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const Entry& candidate = candidates[i];
        if (!SupportsMatching(candidate) || !SupportsMatching(target, candidate, context)) continue;
        const std::optional<MatchedGeometryConfiguration> theirs = MatchedConfig(candidate);
        const std::optional<double> m1 = mine ? mine->MaxDistance() : std::nullopt;
        const std::optional<double> m2 = theirs ? theirs->MaxDistance() : std::nullopt;
        double maxDistance = context.defaultMaxDistance;
        if (m1 && m2) maxDistance = *m1 < *m2 ? *m1 : *m2;
        else if (m1) maxDistance = *m1;
        else if (m2) maxDistance = *m2;
        const GeometryResult g = EntryGeometryResult(candidate, target, context);
        if (g.flag) {
            const double a = g.a.width * g.a.height;
            const double b = g.b.width * g.b.height;
            const double least = a < b ? a : b;
            const double most = a < b ? b : a;
            if (least != 0.0 && most / least >= 3.0 && b >= a) continue;
        }
        const bool within = g.distance <= maxDistance;
        if (!best || g.distance < best->geometry.distance) {
            best = SourceResult{i, g};
            bestWithin = within;
        }
    }
    if (best && bestWithin) return best;
    return std::nullopt;
}

// No matched configuration: false. (AccessibilityPrefersCrossFadeTransitions: not taken, D5.) Insertion: true. Removal: with no
// source or no reuse, !containsItemsInEntry(entry, allowSelf:); otherwise false.
//@re D SwiftUICore Resolver.canMatchEntry(_:isRemoval:allowSelf:sourceResult:)
bool CanMatchEntry(const Entry& entry, bool isRemoval, bool hasSource, bool canReuse, bool itemsInEntry) {
    if (!MatchedConfig(entry)) return false;
    if (!isRemoval) return true;
    if (!hasSource || !canReuse) return !itemsInEntry;
    return false;
}

// For each of the entry's items, each entry of Resolver +8 (the update's entries, the kept removals appended): true when that
// entry's stable id is this one's (skipped with allowSelf), or it contains the item (Entry.contains(item:), seam ContainsItem).
//@re D SwiftUICore Resolver.containsItemsInEntry(_:allowSelf:)
bool ContainsItemsInEntry(const Entry& entry, bool allowSelf, std::span<const Entry> newEntries) {
    for (const Item& item : entry.items)
        for (const Entry& other : newEntries) {
            if (allowSelf && other.stableID == entry.stableID) continue;
            if (other.stableID == entry.stableID || ContainsItem(other, item)) return true;
        }
    return false;
}

// .identity: false. Insertion: true. Removal: false when an entry of the update has this entry's stable id or contains one of its
// items.
//@re D SwiftUICore Resolver.canMaterializeEntry(_:isRemoval:)
bool CanMaterializeEntry(const Entry& entry, bool isRemoval, std::span<const Entry> newEntries) {
    const std::optional<Runtime::GlassEffectTransition> transition = EntryTransition(entry);
    if (transition && *transition == Runtime::GlassEffectTransition::Identity()) return false;
    if (!isRemoval) return true;
    for (const Item& item : entry.items)
        for (const Entry& other : newEntries)
            if (other.stableID == entry.stableID || ContainsItem(other, item)) return false;
    return true;
}

// No offset (+344) or the flag (+360, seam SourceResultFlags: never set): nil. Insertion: the offset, unless the source index
// (+352) lies in a removed range of Resolver +72 (then nil). Removal: (0, 0) when the source index lies in an inserted range,
// else nil.
//@re D SwiftUICore Resolver.resolvedMinOffset(result:isRemoval:)
std::optional<Size> ResolvedMinOffset(const SourceResult& result, bool isRemoval, std::span<const CollectionChange> changes) {
    if (!result.geometry.offset) return std::nullopt;
    if (isRemoval) {
        for (const CollectionChange& c : changes)
            if (c.kind == CollectionChange::Kind::Inserted && result.index >= c.toBegin && result.index < c.toEnd) return Size{0.0, 0.0};
        return std::nullopt;
    }
    for (const CollectionChange& c : changes)
        if (c.kind == CollectionChange::Kind::Removed && result.index >= c.fromBegin && result.index < c.fromEnd) return std::nullopt;
    return result.geometry.offset;
}

// D11, D8, D9, D10 = 1.2, 16, 16, 10 when no override is set (0x190547900..0x190547914).
//@re D SwiftUICore Resolver.adjustMaterializedEntry(_:isRemoval:)
AppearanceSettings MaterializeAppearanceSettings() {
    return {1.2, 16.0, 16.0, 10.0};
}

// D15, D13, D12, D14 = 0.2 (0x3FC999999999999A), 16, 16, 10 when no override is set (0x190545aa8..0x190545ac0).
//@re D SwiftUICore Resolver.adjustMatchedEntry(_:sourceResult:isRemoval:)
AppearanceSettings MatchedAppearanceSettings() {
    return {0.2, 16.0, 16.0, 10.0};
}

// +0 = 0, +8 = 0, +0x10 = 1 (nil), (+0x18, +0x20) = (1.0, 0.0) (0x19137e760), settings (1.2, 16, 16, 10) (0x1913846c0..). Reduce
// Motion's (1.0, 0) is not taken (D5).
//@re D SwiftUICore GlassContainer.Appearance.init()
Appearance AppearanceInit() {
    Appearance a;
    a.factor = 0.0;
    a.pending.reset();
    a.opacity = 1.0;
    a.blurRadius = 0.0;
    a.settings = {1.2, 16.0, 16.0, 10.0};
    return a;
}

// .materialize(contentEffect: .disabled) (tag <= 0x3F, word 0 == 1) or phase 1: unchanged. Phase 0: factor = pending ?? 0,
// opacity 1, blur 0. Phase 2: factor = pending ?? 1, opacity 0, blur = the settings' radius. Both clear the pending value.
//@re D SwiftUICore GlassContainer.Appearance.advance(from:transition:)
void AdvanceAppearance(Appearance& appearance, Runtime::TransitionPhase from, const std::optional<Runtime::GlassEffectTransition>& transition) {
    if (transition && transition->tag <= 0x3F && (transition->word0 & 0xFF) == 1) return;
    if (from == Runtime::TransitionPhase::Identity) return;
    if (from == Runtime::TransitionPhase::WillAppear) {
        appearance.factor = appearance.pending ? *appearance.pending : 0.0;
        appearance.opacity = 1.0;
        appearance.blurRadius = 0.0;
    } else {
        appearance.factor = appearance.pending ? *appearance.pending : 1.0;
        appearance.opacity = 0.0;
        appearance.blurRadius = appearance.settings.blurRadius;
    }
    appearance.pending.reset();
}

// Per axis with size s, maximum m and delta d: t = (s > 0 and m > 1) ? min((s + d) / s, m) : m; scale = (t - 1) f + 1; then
// _ScaleEffect(scale:, anchor: (0.5, 0.5)).effectValue(size:). A negative (s + d) / s traps (BRK #1); here it is a logic error.
//@re D SwiftUICore GlassAppearanceScaleEffect.effectValue(size:)
std::array<double, 9> AppearanceScaleEffect(double factor, const AppearanceSettings& settings, Size size) {
    const double m = settings.scaleMaximum;
    double tx = m;
    if (size.width > 0.0 && m > 1.0) {
        const double r = (size.width + settings.deltaX) / size.width;
        if (r < 0.0) throw std::logic_error("GlassAppearanceScaleEffect: a negative ratio traps");
        tx = r < m ? r : m;
    }
    double ty = m;
    if (size.height > 0.0 && m > 1.0) {
        const double r = (size.height + settings.deltaY) / size.height;
        if (r < 0.0) throw std::logic_error("GlassAppearanceScaleEffect: a negative ratio traps");
        ty = r < m ? r : m;
    }
    const double sx = factor * (tx + -1.0) + 1.0;
    const double sy = factor * (ty + -1.0) + 1.0;
    return ScaleEffectValue(sx, sy, 0.5, 0.5, size);
}

// ResolvedMaterialPath.frame: the rectangle (0, 0, size) under the entry's scale effect, placed at the entry's origin. The
// conversion to the root space and back (CGRect.convert over a projection) is read, not judged.
//@re D SwiftUICore GlassEffectShapePathModifier.ResolvedMaterialPath.frame.getter
Rect AppearanceFrame(Rect frame, double factor, const AppearanceSettings& settings) {
    const std::array<double, 9> m = AppearanceScaleEffect(factor, settings, {frame.width, frame.height});
    return {frame.x + m[6], frame.y + m[7], m[0] * frame.width, m[4] * frame.height};
}

// Option 3 of the glass (function byte at +0x10, value at +0x18 of its box) when present, else the effect's own (+0x30, +0x38).
//@re D SwiftUICore GlassContainer.Effect.resolvedSmoothness.getter
Smoothness ResolvedSmoothness(const std::optional<Smoothness>& glassOption, Smoothness effect) {
    if (glassOption) return *glassOption;
    return effect;
}

// The settings' spring; for update 1 (or Reduce Motion, D5) Spring(duration: 2 pi / sqrt(f1^2 + f0 |f0|), bounce: 0); then
// Animation.spring(_:blendDuration: 0).
//@re D SwiftUICore GlassContainer.TransitionSettings.resolvedTransitionAnimation(in:update:)
Runtime::Animation ResolvedTransitionAnimation(const Runtime::GlassContainerTransitionSettings& settings, bool criticallyDamped) {
    Runtime::SpringValue spring = settings.spring;
    if (criticallyDamped) {
        const double f0 = spring.dampedFrequency;
        const double f1 = spring.decayRate;
        const double magnitude = f0 < 0.0 ? -f0 : f0;
        spring = Runtime::SpringValue::DurationBounce(Runtime::Detail::kTwoPi / std::sqrt(f1 * f1 + f0 * magnitude), 0.0);
    }
    return Runtime::Animation::Spring(spring);
}

// Animation.default is replaced by resolvedTransitionAnimation of the override's TransitionSettings when set, else the default
// ones; any other animation (or none) passes through.
//@re D SwiftUICore GlassContainerResolvedTransaction.updateValue
Runtime::Animation ContainerAnimation(const Runtime::Transaction& transaction) {
    if (!transaction.AnimationIsDefault()) return transaction.animation;
    Runtime::GlassContainerTransitionSettings settings = Runtime::GlassContainerTransitionSettings::Default();
    if (transaction.glassContainerSettingsOverride && transaction.glassContainerSettingsOverride->transition)
        settings = *transaction.glassContainerSettingsOverride->transition;
    return ResolvedTransitionAnimation(settings, false);
}

// The phase unchanged and not animating, or at rest: the transaction passes. Animating (case 1) with update 1: Animation.default
// becomes resolvedTransitionAnimation(update: 1), the critically damped spring. Animating otherwise: a transaction with no
// animation and animations not disabled takes the payload's animation, then Animation.default becomes the transition spring. The
// settings are the override's TransitionSettings when set, else the default ones.
//@re D SwiftUICore GlassContainerResolvedTransaction.updateValue
Runtime::Animation ResolvedTransactionAnimation(const Runtime::Transaction& transaction, const ResolvedPhase& phase) {
    if (!phase.animating) return transaction.animation;
    Runtime::Transaction t = transaction;
    if (!phase.materialized && !t.animation.Animates() && !t.disablesAnimations && phase.fallback) t.animation = *phase.fallback;
    if (!t.AnimationIsDefault()) return t.animation;
    Runtime::GlassContainerTransitionSettings settings = Runtime::GlassContainerTransitionSettings::Default();
    if (t.glassContainerSettingsOverride && t.glassContainerSettingsOverride->transition)
        settings = *t.glassContainerSettingsOverride->transition;
    return ResolvedTransitionAnimation(settings, phase.materialized);
}

// No animation and animations not disabled: the first item whose +120 is set gives its animation. Otherwise unchanged.
//@re D SwiftUICore closure #1 in View.glassEntryShapeAnimation(_:)
Runtime::Animation EntryShapeAnimation(const Entry& entry, const Runtime::Transaction& transaction) {
    if (!transaction.animation.Animates() && !transaction.disablesAnimations)
        for (const Item& item : entry.items)
            if (item.animation) return *item.animation;
    return transaction.animation;
}

// Springs 5..8 (0x190546254..0x1905462b0): (0.5, 0.3), (0.35, 0.6), (0.5, 0.5), (0.5, 0.6); constants 1.2, 1.2, 16, 16, 0.135,
// 0.17, 10.
//@re D SwiftUICore Resolver.adjustMatchedEntry(_:sourceResult:isRemoval:)
ScalePulseSettings DefaultScalePulseSettings() {
    using Runtime::SpringValue;
    return {{SpringValue::DurationBounce(0.5, 0.3), SpringValue::DurationBounce(0.35, 0.6), SpringValue::DurationBounce(0.5, 0.5),
             SpringValue::DurationBounce(0.5, 0.6)},
            {1.2, 1.2, 16.0, 16.0, 0.135, 0.17, 10.0}};
}

// Springs 9, 10 (0x190546484, 0x1905464a8): (0.3, 0), (0.6, 0.2); constants 0.06, 0.18, 6.0.
//@re D SwiftUICore Resolver.adjustMatchedEntry(_:sourceResult:isRemoval:)
TranslationKickSettings DefaultTranslationKickSettings() {
    using Runtime::SpringValue;
    return {{SpringValue::DurationBounce(0.3, 0.0), SpringValue::DurationBounce(0.6, 0.2)}, {0.06, 0.18, 6.0}};
}

// No vector: (0, 0). The vectors summed in order, divided by their count (UCVTF), then by self +0x68.
//@re D SwiftUICore GlassContainer.TranslationKick.kickDistance.getter
Size KickDistance(std::span<const Size> vectors, double divisor) {
    if (vectors.empty()) return {0.0, 0.0};
    double w = 0.0, h = 0.0;
    for (const Size& v : vectors) {
        w = w + v.width;
        h = h + v.height;
    }
    const double count = static_cast<double>(vectors.size());
    w = w / count;
    h = h / count;
    return {w / divisor, h / divisor};
}

} // namespace Glassier::Components::GlassContainer
