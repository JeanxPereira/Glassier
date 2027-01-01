#include <Glassier/Runtime/Layout.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace Glassier::Runtime {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

// The leaf category of each absolute edge (top, left, bottom, right), as Spacing.init() states them.
//@re D SwiftUICore Spacing.init()
SpacingCategory LeafCategory(AbsoluteEdge edge) {
    switch (edge) {
    case AbsoluteEdge::Top: return SpacingCategory::EdgeBelowText();
    case AbsoluteEdge::Left: return SpacingCategory::EdgeRightText();
    case AbsoluteEdge::Bottom: return SpacingCategory::EdgeAboveText();
    case AbsoluteEdge::Right: return SpacingCategory::EdgeLeftText();
    }
    return SpacingCategory::Default();
}

//@own: a proposal side less an amount, 0 at the least; nil stays nil
std::optional<double> Less(std::optional<double> side, double amount) {
    if (!side) return std::nullopt;
    const double v = *side - amount;
    return v > 0.0 ? v : 0.0;   // a negative or NaN result is 0
}

//@own: a child's place in a container by an alignment: the container's guide less the child's
Point Aligned(LayoutChild& child, Size container, Size size, Alignment alignment) {
    const AlignmentKey h = AlignmentKey::Horizontal(alignment.horizontal), v = AlignmentKey::Vertical(alignment.vertical);
    return {DefaultAlignmentValue(h, container) - child.AlignmentValue(h, size), DefaultAlignmentValue(v, container) - child.AlignmentValue(v, size)};
}

//@own: the absolute edges of the horizontal sides, the vertical sides, or both
AbsoluteEdgeSet Sides(bool horizontal, bool vertical) {
    std::uint8_t bits = 0;
    if (vertical) bits |= (1u << static_cast<int>(AbsoluteEdge::Top)) | (1u << static_cast<int>(AbsoluteEdge::Bottom));
    if (horizontal) bits |= (1u << static_cast<int>(AbsoluteEdge::Left)) | (1u << static_cast<int>(AbsoluteEdge::Right));
    return {bits};
}

} // namespace

// The guide's default value in a view of 1 by 1.
//@re D SwiftUICore AlignmentKey.fraction.getter
double AlignmentFraction(HorizontalAlignment a) { return DefaultAlignmentValue(AlignmentKey::Horizontal(a), {1.0, 1.0}); }
//@re D SwiftUICore AlignmentKey.fraction.getter
double AlignmentFraction(VerticalAlignment a) { return DefaultAlignmentValue(AlignmentKey::Vertical(a), {1.0, 1.0}); }

// An entry on a reset edge is dropped unless it is the edge's leaf category, which becomes 0; a reset edge without one gets it.
//@re D SwiftUICore Spacing.reset(_:)
Spacing ResetSpacing(Spacing spacing, AbsoluteEdgeSet edges) {
    Spacing out = Spacing::Empty();
    for (const auto& [key, value] : spacing.Minima()) {
        if (!edges.Contains(key.second)) out.Set(key.first, key.second, value);
    }
    for (const AbsoluteEdge edge : {AbsoluteEdge::Top, AbsoluteEdge::Left, AbsoluteEdge::Bottom, AbsoluteEdge::Right})
        if (edges.Contains(edge)) out.Set(LeafCategory(edge), edge, 0.0);
    return out;
}

// UnaryLayout's default spacing is its child's.
//@re D SwiftUICore UnaryLayout.spacing(in:child:)
Spacing LayoutSpec::GetSpacing(std::span<LayoutChild* const> children, const LayoutContext&) const {
    return children.empty() ? Spacing::Leaf() : children.front()->GetSpacing();
}

//@own: a unary layout passes its child's priority on
double LayoutSpec::LayoutPriority(std::span<LayoutChild* const> children) const {
    return children.empty() ? 0.0 : children.front()->LayoutPriority();
}

// As an inspector names them.
const std::array<EdgeSet, 4> kEdgesInOrder{EdgeSet::Top, EdgeSet::Leading, EdgeSet::Bottom, EdgeSet::Trailing};

// Nil insets read EnvironmentValues.defaultPadding, whose default is EdgeInsets(16, 16, 16, 16) (DefaultPaddingKey.defaultValue 0x1904f1904);
// a side whose edge is not in the set is 0.
//@re D SwiftUICore _PaddingLayout.effectiveInsets(in:)
EdgeInsets PaddingLayout::EffectiveInsets() const {
    EdgeInsets e = insets_.value_or(EdgeInsets{16.0, 16.0, 16.0, 16.0});
    if (!(edges_ & EdgeSet::Top)) e.top = 0.0;
    if (!(edges_ & EdgeSet::Leading)) e.leading = 0.0;
    if (!(edges_ & EdgeSet::Bottom)) e.bottom = 0.0;
    if (!(edges_ & EdgeSet::Trailing)) e.trailing = 0.0;
    return e;
}

//@own: one number while its edges have the same, else one for each
std::vector<LayoutAmount> PaddingLayout::Amounts() const {
    const EdgeInsets e = EffectiveInsets();
    const std::array<std::pair<const char*, double>, 4> sides{{{"top padding", e.top}, {"leading padding", e.leading}, {"bottom padding", e.bottom}, {"trailing padding", e.trailing}}};
    std::vector<LayoutAmount> amounts;
    for (std::size_t i = 0; i < sides.size(); ++i)
        if (edges_ & kEdgesInOrder[i]) amounts.push_back({sides[i].first, sides[i].second});
    if (!amounts.empty() && std::ranges::all_of(amounts, [&](const LayoutAmount& a) { return a.value == amounts.front().value; })) return {{"padding", amounts.front().value}};
    return amounts;
}

//@own: see Amounts
std::shared_ptr<const LayoutSpec> PaddingLayout::With(std::size_t amount, double value) const {
    EdgeInsets e = EffectiveInsets();
    const std::array<double*, 4> sides{&e.top, &e.leading, &e.bottom, &e.trailing};
    const bool together = Amounts().size() == 1;
    for (std::size_t i = 0, at = 0; i < sides.size(); ++i)
        if ((edges_ & kEdgesInOrder[i]) && (together || at++ == amount)) *sides[i] = value;
    return std::make_shared<PaddingLayout>(edges_, e);
}

//@re D SwiftUICore _PaddingLayout.sizeThatFits(in:context:child:)
Size PaddingLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    const EdgeInsets e = EffectiveInsets();
    Size child{};
    if (!children.empty()) child = children.front()->SizeThatFits({Less(proposal.width, e.leading + e.trailing), Less(proposal.height, e.top + e.bottom)});
    const double w = child.width + e.leading + e.trailing, h = child.height + e.top + e.bottom;
    return {w > 0.0 ? w : 0.0, h > 0.0 ? h : 0.0};
}

// The child is proposed what the padding is, less the insets, and put at (leading, top) at its own size. The mirroring for right to left is the
// container's.
//@re D SwiftUICore _PaddingLayout.placement(of:in:)
std::vector<Placement> PaddingLayout::Place(const Rect& bounds, const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (children.empty()) return {};
    const EdgeInsets e = EffectiveInsets();
    // The context's proposed size is the size the padding was placed at.
    (void)proposal;
    const ProposedSize inner{Less(bounds.width, e.leading + e.trailing), Less(bounds.height, e.top + e.bottom)};
    const Size size = children.front()->SizeThatFits(inner);
    return {{{bounds.x + e.leading, bounds.y + e.top, size.width, size.height}, inner}};
}

// Every edge with a non-zero inset is reset.
//@re D SwiftUICore _PaddingLayout.spacing(in:child:)
Spacing PaddingLayout::GetSpacing(std::span<LayoutChild* const> children, const LayoutContext& context) const {
    const EdgeInsets e = EffectiveInsets();
    std::uint8_t mask = 0;
    if (e.top != 0.0) mask |= EdgeSet::Top;
    if (e.leading != 0.0) mask |= EdgeSet::Leading;
    if (e.bottom != 0.0) mask |= EdgeSet::Bottom;
    if (e.trailing != 0.0) mask |= EdgeSet::Trailing;
    return ResetSpacing(LayoutSpec::GetSpacing(children, context), ToAbsolute(mask, context.direction));
}

//@own: the sides it was given
std::vector<LayoutAmount> FrameLayout::Amounts() const {
    std::vector<LayoutAmount> amounts;
    if (width_) amounts.push_back({"width", *width_});
    if (height_) amounts.push_back({"height", *height_});
    return amounts;
}

//@own: see Amounts
std::shared_ptr<const LayoutSpec> FrameLayout::With(std::size_t amount, double value) const {
    const bool across = width_ && amount == 0;
    return std::make_shared<FrameLayout>(across ? std::optional(value) : width_, across ? height_ : std::optional(value), alignment_);
}

// Both sides fixed: the child is not asked. Otherwise a fixed side is proposed as it is and the other passes the proposal on.
//@re D SwiftUICore _FrameLayout.sizeThatFits(in:context:child:)
Size FrameLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (width_ && height_) return {*width_, *height_};
    Size child{};
    if (!children.empty()) child = children.front()->SizeThatFits({width_ ? width_ : proposal.width, height_ ? height_ : proposal.height});
    return {width_.value_or(child.width), height_.value_or(child.height)};
}

// The child is placed so that its alignment guide meets the frame's.
//@re D SwiftUICore _FrameLayout.placement(of:in:)
std::vector<Placement> FrameLayout::Place(const Rect& bounds, const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (children.empty()) return {};
    (void)proposal;
    const ProposedSize inner{width_ ? width_ : std::optional<double>(bounds.width), height_ ? height_ : std::optional<double>(bounds.height)};
    LayoutChild& child = *children.front();
    const Size size = child.SizeThatFits(inner);
    const Point at = Aligned(child, {bounds.width, bounds.height}, size, alignment_);
    return {{{bounds.x + at.x, bounds.y + at.y, size.width, size.height}, inner}};
}

// A fixed width resets the leading and trailing edges, a fixed height the top and bottom ones.
//@re D SwiftUICore _FrameLayout.spacing(in:child:)
Spacing FrameLayout::GetSpacing(std::span<LayoutChild* const> children, const LayoutContext& context) const {
    return ResetSpacing(LayoutSpec::GetSpacing(children, context), Sides(width_.has_value(), height_.has_value()));
}

// SwiftUI's documented fixedSize: the fixed axes proposed nil. _FixedSizeLayout itself is not read (seam FixedSizeLayout).
//@own: the proposal with its fixed axes taken away
ProposedSize FixedSizeLayout::ChildProposal(const ProposedSize& proposal) const {
    return {horizontal_ ? std::nullopt : proposal.width, vertical_ ? std::nullopt : proposal.height};
}

//@own: the child's size under the proposal its fixed axes leave
Size FixedSizeLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    return children.empty() ? Size{} : children.front()->SizeThatFits(ChildProposal(proposal));
}

//@own: the child at the bounds' origin, under the proposal its fixed axes leave
std::vector<Placement> FixedSizeLayout::Place(const Rect& bounds, const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (children.empty()) return {};
    const ProposedSize inner = ChildProposal({bounds.width, bounds.height});
    (void)proposal;
    const Size size = children.front()->SizeThatFits(inner);
    return {{{bounds.x, bounds.y, size.width, size.height}, inner}};
}

// Per axis: the proposal, or the ideal when there is none, clamped to [min, max]; nil when both are nil.
//@re D SwiftUICore _FlexFrameLayout.childProposal(myProposal:)
ProposedSize FlexFrameLayout::ChildProposal(const ProposedSize& proposal) const {
    const auto axis = [](std::optional<double> p, std::optional<double> lo, std::optional<double> ideal, std::optional<double> hi) -> std::optional<double> {
        if (!p) p = ideal;
        if (!p) return std::nullopt;
        return std::min(hi.value_or(kInf), std::max(lo.value_or(-kInf), *p));
    };
    return {axis(proposal.width, o_.minWidth, o_.idealWidth, o_.maxWidth), axis(proposal.height, o_.minHeight, o_.idealHeight, o_.maxHeight)};
}

// A layout of several (0x190bee644): right to left, a horizontal guide is from where the child is once mirrored.
//@re D SwiftUICore UnaryLayoutEngine.explicitAlignment(_:at:)
std::optional<double> LayoutSpec::ExplicitAlignment(AlignmentKey key, Size size, std::span<LayoutChild* const> children, const LayoutContext& context) const {
    const std::optional<std::size_t> of = GuideChild(children.size());
    if (of ? *of >= children.size() : children.empty() || !std::isfinite(size.width) || !std::isfinite(size.height)) return std::nullopt;
    const std::vector<Placement> placed = Place({0.0, 0.0, size.width, size.height}, {size.width, size.height}, children, context);
    if (!of) {
        std::optional<double> value;
        std::size_t stated = 0;
        for (std::size_t i = 0; i < children.size() && i < placed.size(); ++i) {
            const Rect& f = placed[i].frame;
            const std::optional<double> guide = placed[i].shown ? children[i]->ExplicitAlignment(key, {f.width, f.height}) : std::nullopt;
            if (!guide) continue;
            const bool mirrored = context.direction == LayoutDirection::RightToLeft;
            const double from = key.axis == Axis::Vertical ? f.y : mirrored ? size.width - f.x - f.width : f.x;
            CombineExplicit(key, *guide + from, stated++, value);
        }
        return value;
    }
    if (*of >= placed.size()) return std::nullopt;
    const Rect& frame = placed[*of].frame;
    const std::optional<double> guide = children[*of]->ExplicitAlignment(key, {frame.width, frame.height});
    if (!guide) return std::nullopt;
    return *guide + (key.axis == Axis::Horizontal ? frame.x : frame.y);
}

//@re D SwiftUICore _FlexFrameLayout.sizeThatFits(in:context:child:)
Size FlexFrameLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    struct Side {
        double value = 0.0;
        bool needsChild = false;
    };
    const auto first = [](std::optional<double> p, std::optional<double> lo, std::optional<double> ideal, std::optional<double> hi) {
        Side s;
        if (!p) {
            s.value = ideal.value_or(0.0), s.needsChild = !ideal;
            return s;
        }
        s.value = std::min(hi.value_or(kInf), std::max(lo.value_or(-kInf), *p));
        s.needsChild = !(lo && hi && *lo <= *hi);
        return s;
    };
    Side w = first(proposal.width, o_.minWidth, o_.idealWidth, o_.maxWidth), h = first(proposal.height, o_.minHeight, o_.idealHeight, o_.maxHeight);
    if ((w.needsChild || h.needsChild) && !children.empty()) {
        const ProposedSize inner = ChildProposal(proposal);
        const Size actual = children.front()->SizeThatFits(inner);
        // dimension(min:max:childProposal:childActual:) (0x190e50c34).
        const auto dimension = [](std::optional<double> lo, std::optional<double> hi, std::optional<double> p, double a) {
            if (!lo && hi) return std::min(std::max(p.value_or(-kInf), a), *hi);
            if (!lo && !hi) return a;
            if (lo && (!hi || *lo > *hi)) return std::max(*lo, std::min(p.value_or(kInf), a));
            return std::clamp(a, *lo, *hi);
        };
        if (w.needsChild) w.value = dimension(o_.minWidth, o_.maxWidth, inner.width, actual.width);
        if (h.needsChild) h.value = dimension(o_.minHeight, o_.maxHeight, inner.height, actual.height);
    }
    return {w.value, h.value};
}

// childPlacementProposal (0x190e50ce8): an axis with an ideal, or placed with a proposal, gives the child the frame's size; one without an ideal
// placed with no proposal gives nil while the size is strictly inside [min, max].
//@re D SwiftUICore _FlexFrameLayout.placement(of:in:)
std::vector<Placement> FlexFrameLayout::Place(const Rect& bounds, const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (children.empty()) return {};
    const auto axis = [](double size, std::optional<double> placed, std::optional<double> lo, std::optional<double> ideal, std::optional<double> hi) -> std::optional<double> {
        if (ideal || placed) return size;
        const bool inside = lo.value_or(-kInf) < size && (hi ? size < *hi : size != kInf);
        return inside ? std::nullopt : std::optional<double>(size);
    };
    const ProposedSize inner{axis(bounds.width, proposal.width, o_.minWidth, o_.idealWidth, o_.maxWidth), axis(bounds.height, proposal.height, o_.minHeight, o_.idealHeight, o_.maxHeight)};
    LayoutChild& child = *children.front();
    const Size size = child.SizeThatFits(inner);
    const Point at = Aligned(child, {bounds.width, bounds.height}, size, o_.alignment);
    return {{{bounds.x + at.x, bounds.y + at.y, size.width, size.height}, inner}};
}

//@re D SwiftUICore _FlexFrameLayout.spacing(in:child:)
Spacing FlexFrameLayout::GetSpacing(std::span<LayoutChild* const> children, const LayoutContext& context) const {
    const bool horizontal = o_.minWidth || o_.idealWidth || o_.maxWidth, vertical = o_.minHeight || o_.idealHeight || o_.maxHeight;
    return ResetSpacing(LayoutSpec::GetSpacing(children, context), Sides(horizontal, vertical));
}

namespace {

//@own: the highest priority among children
double TopPriority(std::span<LayoutChild* const> children) {
    double p = -kInf;
    for (LayoutChild* c : children) p = std::max(p, c->LayoutPriority());
    return p;
}

} // namespace

// Only the children of the highest priority count: the widest extent before and after the alignment guide, each way.
//@re D SwiftUICore _ZStackLayout.sizeThatFits(proposal:subviews:cache:)
Size ZStackLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (children.empty()) return {};
    const double top = TopPriority(children);
    const AlignmentKey hk = AlignmentKey::Horizontal(alignment_.horizontal), vk = AlignmentKey::Vertical(alignment_.vertical);
    double a = -kInf, b = -kInf, c = -kInf, d = -kInf;
    for (LayoutChild* child : children) {
        if (child->LayoutPriority() != top) continue;
        const Size s = child->SizeThatFits(proposal);
        const double h = child->AlignmentValue(hk, s), v = child->AlignmentValue(vk, s);
        a = std::max(a, h), b = std::max(b, v), c = std::max(c, s.width - h), d = std::max(d, s.height - v);
    }
    return {a + c, b + d};
}

// The reference point is the largest guide among the top-priority children asked with the ZStack's size; every child, sized for that size, puts
// its own guide on it.
//@re D SwiftUICore _ZStackLayout.placeSubviews(in:proposal:subviews:cache:)
std::vector<Placement> ZStackLayout::Place(const Rect& bounds, const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    (void)proposal;
    const ProposedSize inner{bounds.width, bounds.height};
    const double top = TopPriority(children);
    const AlignmentKey hk = AlignmentKey::Horizontal(alignment_.horizontal), vk = AlignmentKey::Vertical(alignment_.vertical);
    double rx = -kInf, ry = -kInf;
    for (LayoutChild* child : children) {
        if (child->LayoutPriority() != top) continue;
        const Size s = child->SizeThatFits(inner);
        rx = std::max(rx, child->AlignmentValue(hk, s)), ry = std::max(ry, child->AlignmentValue(vk, s));
    }
    std::vector<Placement> out;
    for (LayoutChild* child : children) {
        const Size s = child->SizeThatFits(inner);
        out.push_back({{bounds.x + rx - child->AlignmentValue(hk, s), bounds.y + ry - child->AlignmentValue(vk, s), s.width, s.height}, inner});
    }
    return out;
}

// Seam ZStackSpacing: the union of the top-priority children's spacing.
//@re D SwiftUICore _ZStackLayout.spacing(subviews:cache:)
Spacing ZStackLayout::GetSpacing(std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (children.empty()) return Spacing::Zero();
    const double top = TopPriority(children);
    Spacing out = Spacing::Empty();
    for (LayoutChild* child : children)
        if (child->LayoutPriority() == top) out.Incorporate({0xF}, child->GetSpacing());
    return out;
}

// The secondary changes nothing of the primary's layout.
//@re D SwiftUICore SecondaryLayerGeometryQuery.value.getter
Size SecondaryLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    return primary_ < children.size() ? children[primary_]->SizeThatFits(proposal) : Size{};
}

// The secondary is proposed the primary's size, both sides concrete, and its guide is put on the primary's. Right to left the query mirrors it
// about the primary's centre, which the Graph's mirror in the bounds is.
//@re D SwiftUICore SecondaryLayerGeometryQuery.value.getter
std::vector<Placement> SecondaryLayout::Place(const Rect& bounds, const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (primary_ >= children.size()) return {};
    LayoutChild& primary = *children[primary_];
    const Size p{bounds.width, bounds.height};
    std::vector<Placement> out(children.size());
    out[primary_] = {bounds, proposal};
    const AlignmentKey hk = AlignmentKey::Horizontal(alignment_.horizontal), vk = AlignmentKey::Vertical(alignment_.vertical);
    for (std::size_t i = 0; i < children.size(); ++i) {
        if (i == primary_) continue;
        LayoutChild& secondary = *children[i];
        const ProposedSize asked{p.width, p.height};
        const Size s = secondary.SizeThatFits(asked);
        const double x = bounds.x + primary.AlignmentValue(hk, p) - secondary.AlignmentValue(hk, s);
        const double y = bounds.y + primary.AlignmentValue(vk, p) - secondary.AlignmentValue(vk, s);
        out[i] = {{x, y, s.width, s.height}, asked};
    }
    return out;
}

//@own: the primary's spacing; the secondary's is not used
Spacing SecondaryLayout::GetSpacing(std::span<LayoutChild* const> children, const LayoutContext&) const {
    return primary_ < children.size() ? children[primary_]->GetSpacing() : Spacing::Leaf();
}

//@own: the primary's priority
double SecondaryLayout::LayoutPriority(std::span<LayoutChild* const> children) const {
    return primary_ < children.size() ? children[primary_]->LayoutPriority() : 0.0;
}

// _OffsetEffect is a GeometryEffect: no layout function of its own, so the child's size is the modified view's.
//@re D SwiftUICore _OffsetEffect.effectValue(size:)
Size OffsetLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    return children.empty() ? Size{} : children.front()->SizeThatFits(proposal);
}

// The translation moves the drawing: the child is drawn at its place moved by (x, y).
//@re D SwiftUICore _OffsetEffect.effectValue(size:)
std::vector<Placement> OffsetLayout::Place(const Rect& bounds, const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (children.empty()) return {};
    return {{{bounds.x + x_, bounds.y + y_, bounds.width, bounds.height}, proposal}};
}

// A side that is not proposed is the child's.
//@re D SwiftUICore _PositionLayout.sizeThatFits(in:context:child:)
Size PositionLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (proposal.width && proposal.height) return {*proposal.width, *proposal.height};
    const Size child = children.empty() ? Size{} : children.front()->SizeThatFits(proposal);
    return {proposal.width.value_or(child.width), proposal.height.value_or(child.height)};
}

//@re D SwiftUICore _PositionLayout.placement(of:in:)
std::vector<Placement> PositionLayout::Place(const Rect& bounds, const ProposedSize&, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (children.empty()) return {};
    const ProposedSize inner{bounds.width, bounds.height};
    const Size size = children.front()->SizeThatFits(inner);
    return {{{bounds.x + at_.x - size.width * 0.5, bounds.y + at_.y - size.height * 0.5, size.width, size.height}, inner}};
}

//@own: the child's size
Size AlignmentGuideLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    return children.empty() ? Size{} : children.front()->SizeThatFits(proposal);
}
//@own: the child where the modifier is
std::vector<Placement> AlignmentGuideLayout::Place(const Rect& bounds, const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (children.empty()) return {};
    return {{bounds, proposal}};
}
// `compute` is told the child's own guides, so one of the same key further in is what it reads.
//@re D SwiftUICore _AlignmentWritingModifier
std::optional<double> AlignmentGuideLayout::ExplicitAlignment(AlignmentKey key, Size size, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (children.empty()) return std::nullopt;
    return key == key_ ? std::optional(compute_(ViewDimensions(children.front(), size))) : children.front()->ExplicitAlignment(key, size);
}

// A length that is negative is 0, one that is not finite is none.
//@re D SwiftUICore ContainerRelativeFrameModifier
FrameLayout ContainerRelativeLayout::Frame(Size container) const {
    const auto length = [&](bool along, double whole, Axis axis) -> std::optional<double> {
        if (!along) return std::nullopt;
        double l = whole;
        if (o_.length) l = o_.length(whole, axis);
        else if (o_.count) {
            const double part = std::max(whole - o_.spacing * (*o_.count - 1), 0.0) / *o_.count;
            l = part * o_.span + o_.spacing * (o_.span - 1);
        }
        if (!std::isfinite(l)) return std::nullopt;
        return std::max(l, 0.0);
    };
    return FrameLayout(length(o_.horizontal, container.width, Axis::Horizontal), length(o_.vertical, container.height, Axis::Vertical), o_.alignment);
}
//@own: the frame's
Size ContainerRelativeLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext& context) const {
    return Frame(context.container).SizeThatFits(proposal, children, context);
}
//@own: the frame's
std::vector<Placement> ContainerRelativeLayout::Place(const Rect& bounds, const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext& context) const {
    return Frame(context.container).Place(bounds, proposal, children, context);
}
//@own: the frame's
Spacing ContainerRelativeLayout::GetSpacing(std::span<LayoutChild* const> children, const LayoutContext& context) const { return Frame(context.container).GetSpacing(children, context); }

namespace {

// scaledToFit (0x190b45008) takes the least scale of the sides proposed, scaledToFill (0x190b45164) the greatest; a side of 0 over 0 has none.
//@re D SwiftUICore CGSize.scaledToFit(_:)
Size ScaledTo(Size ratio, const ProposedSize& proposal, ContentMode mode) {
    const bool fit = mode == ContentMode::Fit;
    double scale = fit ? kInf : -kInf;
    const auto side = [&](std::optional<double> p, double r) {
        if (!p || (*p == 0.0 && r == 0.0)) return;
        const double s = *p / r;
        scale = fit ? std::min(scale, s) : std::max(scale, s);
    };
    side(proposal.width, ratio.width), side(proposal.height, ratio.height);
    return {ratio.width == 0.0 ? 0.0 : ratio.width * scale, ratio.height == 0.0 ? 0.0 : ratio.height * scale};
}

} // namespace

// The ratio is (ratio, 1), or the child's size for no proposal; a proposal with neither side is passed on.
//@re D SwiftUICore _AspectRatioLayout.spaceOffered(to:in:)
ProposedSize AspectRatioLayout::SpaceOffered(const ProposedSize& proposal, LayoutChild& child) const {
    if (!proposal.width && !proposal.height) return proposal;
    const Size ratio = ratio_ ? Size{*ratio_, 1.0} : child.SizeThatFits({});
    const Size offered = ScaledTo(ratio, proposal, mode_);
    return {offered.width, offered.height};
}

//@re D SwiftUICore _AspectRatioLayout.sizeThatFits(in:context:child:)
Size AspectRatioLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    return children.empty() ? Size{} : children.front()->SizeThatFits(SpaceOffered(proposal, *children.front()));
}

// The child's centre is the bounds' centre.
//@re D SwiftUICore _AspectRatioLayout.placement(of:in:)
std::vector<Placement> AspectRatioLayout::Place(const Rect& bounds, const ProposedSize&, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (children.empty()) return {};
    const ProposedSize offered = SpaceOffered({bounds.width, bounds.height}, *children.front());
    const Size size = children.front()->SizeThatFits(offered);
    return {{{bounds.x + (bounds.width - size.width) * 0.5, bounds.y + (bounds.height - size.height) * 0.5, size.width, size.height}, offered}};
}

// Each child but the last is asked its size with the constrained axes not proposed; one no longer than the proposal there is taken (an axis
// without a proposal takes any length that is a number).
//@re D SwiftUI SizeFittingState.applyChildren(selectLast:to:)
std::size_t ViewThatFitsLayout::Choose(const ProposedSize& proposal, std::span<LayoutChild* const> children) const {
    const auto fits = [](double length, std::optional<double> room) { return room ? length <= *room : !std::isnan(length); };
    for (std::size_t i = 0; i + 1 < children.size(); ++i) {
        const Size ideal = children[i]->SizeThatFits({horizontal_ ? std::nullopt : proposal.width, vertical_ ? std::nullopt : proposal.height});
        if ((!horizontal_ || fits(ideal.width, proposal.width)) && (!vertical_ || fits(ideal.height, proposal.height))) return i;
    }
    return children.empty() ? 0 : children.size() - 1;
}

// Its spacing is its first child's (0x19afbad3c), the default of a layout here.
//@re D SwiftUI SizeFittingLayoutComputer.Engine.sizeThatFits(_:)
Size ViewThatFitsLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    return children.empty() ? Size{} : children[Choose(proposal, children)]->SizeThatFits(proposal);
}

//@re D SwiftUI SizeFittingState.applyChildren(selectLast:to:)
std::vector<Placement> ViewThatFitsLayout::Place(const Rect& bounds, const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    std::vector<Placement> out(children.size(), Placement{bounds, proposal, false});
    if (!children.empty()) out[Choose(proposal, children)].shown = true;
    return out;
}

//@re D SwiftUI SizeFittingLayoutComputer.Engine.explicitAlignment(_:at:)
std::optional<double> ViewThatFitsLayout::ExplicitAlignment(AlignmentKey key, Size size, std::span<LayoutChild* const> children, const LayoutContext&) const {
    return children.empty() ? std::nullopt : children[Choose({size.width, size.height}, children)]->ExplicitAlignment(key, size);
}

// Along its axis max(minLength, proposal), the minimum when there is no proposal; across, 0. Outside a stack both ways (seam
// SpacerUnknownOrientation for its spacing).
//@re D SwiftUICore SpacerLayoutComputer.Engine.sizeThatFits(_:)
Size SpacerLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const>, const LayoutContext& context) const {
    const double m = minLength_.value_or(DefaultSpacing(context.enclosingAxis.value_or(Axis::Horizontal)));
    const auto grow = [m](std::optional<double> p) { return std::max(m, p.value_or(-kInf)); };
    if (!context.enclosingAxis) return {grow(proposal.width), grow(proposal.height)};
    if (*context.enclosingAxis == Axis::Horizontal) return {grow(proposal.width), 0.0};
    return {0.0, grow(proposal.height)};
}

// The default category at 0 on the two edges of its axis.
//@re D SwiftUICore SpacerLayoutComputer.Engine.spacing()
Spacing SpacerLayout::GetSpacing(std::span<LayoutChild* const>, const LayoutContext& context) const {
    Spacing s = Spacing::Empty();
    if (context.enclosingAxis == Axis::Vertical) {
        s.Set(SpacingCategory::Default(), AbsoluteEdge::Top, 0.0), s.Set(SpacingCategory::Default(), AbsoluteEdge::Bottom, 0.0);
    } else {
        s.Set(SpacingCategory::Default(), AbsoluteEdge::Left, 0.0), s.Set(SpacingCategory::Default(), AbsoluteEdge::Right, 0.0);
    }
    return s;
}

// Pass 1 takes the fixed widths and the spacings between items from the width; pass 2 shares what is left among the flexible and adaptive
// items in order, an adaptive one making as many columns of its minimum as fit; the columns that do not fill the width move by the slack times
// the grid's alignment.
//@re D SwiftUI HVGrid.minorGeometry(updatingSize:)
std::vector<GridColumn> GridColumns(std::span<const GridItem> items, double alignment, double width, Axis across) {
    std::vector<GridColumn> out;
    if (items.empty() || !std::isfinite(width)) return out;
    const auto spacingOf = [across](const GridItem& item) { return item.spacing.value_or(DefaultSpacing(across)); };
    double avail = width;
    std::size_t n = 0;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].kind == GridItem::Kind::Fixed) avail -= items[i].a;
        else ++n;
        if (i + 1 < items.size()) avail -= spacingOf(items[i]);
    }
    const auto anchorOf = [&](const GridItem& item) -> std::pair<double, double> {
        if (!item.alignment) return {alignment, 0.5};
        const double x = AlignmentFraction(item.alignment->horizontal), y = AlignmentFraction(item.alignment->vertical);
        return across == Axis::Horizontal ? std::pair{x, y} : std::pair{y, x};
    };
    double x = 0.0;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const GridItem& item = items[i];
        const double s = spacingOf(item);
        const auto [ax, ay] = anchorOf(item);
        double consumed = 0.0;
        if (item.kind == GridItem::Kind::Fixed) {
            out.push_back({x, item.a, ax, ay});
            consumed = item.a;
        } else if (item.kind == GridItem::Kind::Flexible) {
            const double share = std::max(avail, 0.0) / static_cast<double>(n);
            const double length = std::min(std::max(share, item.a), item.b);
            out.push_back({x, length, ax, ay});
            consumed = length, avail -= length, --n;
        } else {
            const double share = std::max(avail, 0.0) / static_cast<double>(n);
            const double count = std::max(std::floor((share - item.a) / (s + item.a)), 0.0) + 1.0;
            const double w = std::min((share - s * (count - 1.0)) / count, item.b);
            for (int k = 0; k < static_cast<int>(count); ++k) out.push_back({x + k * (w + s), w, ax, ay});
            consumed = w * count + s * (count - 1.0), avail -= consumed, --n;
        }
        x += consumed;
        if (i + 1 < items.size()) x += s;
    }
    if (x < width)
        for (GridColumn& c : out) c.origin += (width - x) * alignment;
    return out;
}

// The content is asked nil on the scrolled axes; the scroll view takes the proposal on a scrolled axis that has one, the content's size
// otherwise, plus the margins.
//@re D SwiftUI ScrollViewLayoutComputer.Engine.sizeThatFits(_:)
Size ScrollViewLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    const ProposedSize inner{Less(proposal.width, margins_.leading + margins_.trailing), Less(proposal.height, margins_.top + margins_.bottom)};
    Size size{};
    if (!horizontal_ && !vertical_) {
        size = {inner.width.value_or(10.0), inner.height.value_or(10.0)};
    } else {
        // ScrollViewUtilities.sizeThatFits(in:contentComputer:axes:) (0x19a6b45f0).
        Size content{};
        if (!children.empty()) content = children.front()->SizeThatFits({horizontal_ ? std::nullopt : inner.width, vertical_ ? std::nullopt : inner.height});
        size.width = horizontal_ && inner.width ? *inner.width : content.width;
        size.height = vertical_ && inner.height ? *inner.height : content.height;
    }
    return {size.width + margins_.leading + margins_.trailing, size.height + margins_.top + margins_.bottom};
}

// ScrollViewContentFrame: the content at the top-leading corner of the area inside the margins, the area's size on an axis that does not scroll
// and its own on one that does (seam ScrollContentRounding).
//@re D SwiftUI ScrollViewContentFrame.value.getter
std::vector<Placement> ScrollViewLayout::Place(const Rect& bounds, const ProposedSize&, std::span<LayoutChild* const> children, const LayoutContext& context) const {
    if (children.empty()) return {};
    const EdgeInsets margins = MarginsIn(bounds, context);
    const Size area{std::max(bounds.width - margins.leading - margins.trailing, 0.0), std::max(bounds.height - margins.top - margins.bottom, 0.0)};
    if (!horizontal_ && !vertical_) return {{{bounds.x + margins.leading, bounds.y + margins.top, area.width, area.height}, {area.width, area.height}}};
    const ProposedSize asked{horizontal_ ? std::nullopt : std::optional<double>(area.width), vertical_ ? std::nullopt : std::optional<double>(area.height)};
    const Size content = children.front()->SizeThatFits(asked);
    const Size size{horizontal_ ? content.width : area.width, vertical_ ? content.height : area.height};
    return {{{bounds.x + margins.leading, bounds.y + margins.top, size.width, size.height}, asked}};
}

namespace {
// Two edges of a layout are one within this.
constexpr double kSameEdge = 0.5;
} // namespace

// AppKitScrollView.updateResolvedContentInsets: the margins and the safe area together.
//@own: the margins, what it reached under, and what lies over the top of one that begins at the tree's
EdgeInsets ScrollViewLayout::MarginsIn(const Rect& bounds, const LayoutContext& context) const {
    const EdgeInsets& u = context.under;
    EdgeInsets margins{margins_.top + u.top, margins_.leading + u.leading, margins_.bottom + u.bottom, margins_.trailing + u.trailing};
    if (underTop_ > 0.0 && bounds.y < kSameEdge) margins.top += underTop_;
    return margins;
}

//@own: the scroll view's own size
Size ReachSafeAreaLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    return children.empty() ? Size{} : children.front()->SizeThatFits(proposal);
}

// A scroll view whose frame meets the safe area's edge extends to the window's, and its automatic content insets take what it went under.
//@own: the scroll view up to the tree's top where it begins at the edge of the safe area
std::vector<Placement> ReachSafeAreaLayout::Place(const Rect& bounds, const ProposedSize&, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (children.empty()) return {};
    Rect frame = bounds;
    if (std::abs(bounds.y - underTop_) < kSameEdge) frame.height += frame.y, frame.y = 0.0;
    return {{frame, {frame.width, frame.height}}};
}

//@own: the child's own size
Size IgnoresSafeAreaLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    return children.empty() ? Size{} : children.front()->SizeThatFits(proposal);
}

// A child that does not take the room it is given there is at the edge it was let over, or in the corner of two that meet; else in the middle.
//@re D SwiftUICore _SafeAreaIgnoringLayout.placement(of:in:)
std::vector<Placement> IgnoresSafeAreaLayout::Place(const Rect& bounds, const ProposedSize&, std::span<LayoutChild* const> children, const LayoutContext&) const {
    if (children.empty()) return {};
    Rect frame = bounds;
    if (edges_ & EdgeSet::Top && underTop_ > 0.0 && std::abs(bounds.y - underTop_) < kSameEdge) frame.height += frame.y, frame.y = 0.0;
    const ProposedSize asked{frame.width, frame.height};
    const Size size = children.front()->SizeThatFits(asked);
    const bool top = edges_ & EdgeSet::Top, leading = edges_ & EdgeSet::Leading, bottom = edges_ & EdgeSet::Bottom, trailing = edges_ & EdgeSet::Trailing;
    const bool named = !(top && bottom) && !(leading && trailing);
    const double across = !named || leading == trailing ? 0.5 : leading ? 0.0 : 1.0, down = !named || top == bottom ? 0.5 : top ? 0.0 : 1.0;
    return {{{frame.x + (frame.width - size.width) * across, frame.y + (frame.height - size.height) * down, size.width, size.height}, asked}};
}

// spacing nil: the preference of the two views facing each other (the bar before the content at a first edge, after it at a last one; the order is
// inferred), else Spacing.defaultValue.
//@re D SwiftUICore InsetViewLayout.spacing
double InsetViewLayout::SpacingBetween(std::span<LayoutChild* const> children, const LayoutContext& context) const {
    if (spacing_) return *spacing_;
    if (children.size() < 2) return DefaultSpacing(Along());
    const Spacing content = children[0]->GetSpacing(), bar = children[1]->GetSpacing();
    const std::optional<double> d = First() ? bar.DistanceToSuccessorView(Along(), context.direction, content) : content.DistanceToSuccessorView(Along(), context.direction, bar);
    return d.value_or(DefaultSpacing(Along()));
}

// The bar is proposed the parent's side across and, along the axis, what is left after the spacing and the content's minimum: the content's length
// for the parent's side across and a length of 0 (primaryMinimum, 0x1912b69f0).
//@re D SwiftUICore InsetViewLayout.secondaryProposal(parentProposal:spacing:)
ProposedSize InsetViewLayout::BarProposal(const ProposedSize& parent, double spacing, LayoutChild& content) const {
    const auto left = [&](double length, double minimum) { return std::max(std::max(length - spacing, 0.0) - minimum, 0.0); };
    if (Along() == Axis::Vertical) return {parent.width, parent.height ? std::optional(left(*parent.height, content.SizeThatFits({parent.width, 0.0}).height)) : std::nullopt};
    return {parent.width ? std::optional(left(*parent.width, content.SizeThatFits({0.0, parent.height}).width)) : std::nullopt, parent.height};
}

// Along the axis the spacing, the content and the bar; across, the longer of the two.
//@re D SwiftUICore InsetViewLayout.sizeThatFits
Size InsetViewLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext& context) const {
    if (children.size() < 2) return children.empty() ? Size{} : children.front()->SizeThatFits(proposal);
    const double spacing = SpacingBetween(children, context);
    const Size bar = children[1]->SizeThatFits(BarProposal(proposal, spacing, *children[0]));
    if (Along() == Axis::Vertical) {
        const Size content = children[0]->SizeThatFits({proposal.width, Less(proposal.height, spacing + bar.height)});
        return {std::max(content.width, bar.width), spacing + content.height + bar.height};
    }
    const Size content = children[0]->SizeThatFits({Less(proposal.width, spacing + bar.width), proposal.height});
    return {spacing + content.width + bar.width, std::max(content.height, bar.height)};
}

// The bar on its edge, lined up with the content by the alignment across; the content at the other end (seam InsetBarPlacement).
//@re D SwiftUICore InsetViewLayout.childGeometry()
std::vector<Placement> InsetViewLayout::Place(const Rect& bounds, const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext& context) const {
    if (children.size() < 2) return children.empty() ? std::vector<Placement>{} : std::vector<Placement>{{bounds, proposal}};
    const double spacing = SpacingBetween(children, context);
    const ProposedSize barAsked = BarProposal({bounds.width, bounds.height}, spacing, *children[0]);
    const Size bar = children[1]->SizeThatFits(barAsked);
    const bool down = Along() == Axis::Vertical;
    const double taken = spacing + (down ? bar.height : bar.width);
    const ProposedSize contentAsked = down ? ProposedSize{bounds.width, Less(bounds.height, taken)} : ProposedSize{Less(bounds.width, taken), bounds.height};
    const Size content = children[0]->SizeThatFits(contentAsked);
    const double across = children[0]->AlignmentValue(alignment_, content) - children[1]->AlignmentValue(alignment_, bar);
    Rect contentAt{bounds.x, bounds.y, content.width, content.height}, barAt{bounds.x, bounds.y, bar.width, bar.height};
    if (down) {
        barAt.x += across;
        if (First()) contentAt.y += taken;
        else barAt.y += bounds.height - bar.height;
    } else {
        barAt.y += across;
        if (First()) contentAt.x += taken;
        else barAt.x += bounds.width - bar.width;
    }
    return {{contentAt, contentAsked}, {barAt, barAsked}};
}

//@re D SwiftUICore InsetViewLayout.primarySafeAreaInsets()
std::optional<EdgeInsets> InsetViewLayout::SafeAreaInset(const Rect& bounds, std::span<LayoutChild* const> children, const LayoutContext& context) const {
    if (!gives_ || children.size() < 2) return std::nullopt;
    const double spacing = SpacingBetween(children, context);
    const Size bar = children[1]->SizeThatFits(BarProposal({bounds.width, bounds.height}, spacing, *children[0]));
    EdgeInsets out;
    (edge_ == Edge::Top ? out.top : edge_ == Edge::Leading ? out.leading : edge_ == Edge::Bottom ? out.bottom : out.trailing) = spacing + (Along() == Axis::Vertical ? bar.height : bar.width);
    return out;
}

// The content's spacing on its far edge and the bar's on its own; seam: the exact edges InsetViewLayout incorporates are not read, the content's
// is taken.
//@own: the content's spacing stands for the group's
Spacing InsetViewLayout::GetSpacing(std::span<LayoutChild* const> children, const LayoutContext&) const {
    return children.empty() ? Spacing::Leaf() : children.front()->GetSpacing();
}

// Beside its label while the ideal widths and their gaps are less than what the label leaves (its own width and a gap, 0.45 of the row at most),
// or when the width is not finite; else under it.
//@re D SwiftUI GroupedFormRowLayout.Cache.updateArrangementOrientation
bool GroupedFormRowLayout::Beside(std::optional<double> width, std::span<LayoutChild* const> children) {
    if (!width || !std::isfinite(*width) || children.size() < 2) return true;
    double values = 0.0;
    for (std::size_t i = 1; i < children.size(); ++i) values += children[i]->SizeThatFits({}).width + Gap;
    return *width - std::min(children[0]->SizeThatFits({}).width + Gap, *width * LabelShare) > values;
}

// Beside: a value is proposed what is left after the label, the values before it and its gap, or (1 - 0.45) of the row when that is less and the value's
// ideal width is under it; a label wider than its share leaves the values (1 - 0.45) at most. Under: the row's width. The label then has what
// the values left. The values' heights are proposed nothing where Apple hands on the row's.
//@re D SwiftUI GroupedFormRowLayout.Cache.updateDimensions
GroupedFormRowLayout::Arrangement GroupedFormRowLayout::Arrange(std::optional<double> width, std::span<LayoutChild* const> children) {
    Arrangement out{Beside(width, children), std::vector<Entry>(children.size())};
    std::vector<Entry>& entries = out.entries;
    if (children.empty()) return out;
    if (!width || !std::isfinite(*width)) {
        for (std::size_t i = 0; i < children.size(); ++i) entries[i].size = children[i]->SizeThatFits({});
    } else if (out.beside) {
        const double ideal = children[0]->SizeThatFits({}).width + Gap, share = *width * LabelShare, most = *width - share;
        double left = *width, room = share < ideal ? std::min(most, *width - share) : *width - ideal;
        for (std::size_t i = 1; i < children.size(); ++i) {
            const double all = room - Gap;
            const double proposed = most < all && children[i]->SizeThatFits({}).width < most ? most : all;
            entries[i].size = children[i]->SizeThatFits({proposed, std::nullopt});
            left -= Gap + entries[i].size.width, room -= Gap + entries[i].size.width;
        }
        entries[0].size = children[0]->SizeThatFits({left, std::nullopt});
    } else {
        for (std::size_t i = 0; i < children.size(); ++i) entries[i].size = children[i]->SizeThatFits({*width, std::nullopt});
    }
    for (std::size_t i = 1; i < children.size(); ++i)
        if (const bool* const reduces = children[i]->Trait<ReducedFormRowBottomKey>(); reduces && *reduces) entries[i].reduced = ReducedFormRowBottomKey::Reduction;
    if (out.beside) AlignValues(children, entries);
    return out;
}

// The label's first text baseline when it and every value have one is the line the values are lined up on; else their centres on the
// label's firstTextLineCenter, and without one .top with 0. yOffset = L - item[alignment], 0 below -5.
//@re D SwiftUI GroupedFormRowLayout.updateAlignment
void GroupedFormRowLayout::AlignValues(std::span<LayoutChild* const> children, std::vector<Entry>& entries) {
    const AlignmentKey baseline = AlignmentKey::Vertical(VerticalAlignment::FirstTextBaseline);
    const std::optional<double> label = children[0]->ExplicitAlignment(baseline, entries[0].size);
    bool valuesHaveBaselines = children.size() > 1;
    for (std::size_t i = 1; i < children.size(); ++i) valuesHaveBaselines = valuesHaveBaselines && children[i]->ExplicitAlignment(baseline, entries[i].size).has_value();
    const std::optional<double> middle = children[0]->ExplicitAlignment(AlignmentKey::Vertical(VerticalAlignment::FirstTextLineCenter), entries[0].size);
    const bool onBaseline = label && valuesHaveBaselines;
    if (!onBaseline && !middle) return;
    const AlignmentKey key = onBaseline ? baseline : AlignmentKey::Vertical(VerticalAlignment::Center);
    for (std::size_t i = 1; i < children.size(); ++i) {
        const double offset = (onBaseline ? *label : *middle) - children[i]->AlignmentValue(key, entries[i].size);
        const bool* const top = children[i]->Trait<TopAlignedFormValueKey>();
        entries[i].yOffset = offset < GroupedFormRowLayout::OffsetFloor || (top && *top) ? 0.0 : offset;
    }
}

// Beside: the height is the label's and, for each value, yOffset + height; the width the label's and each value's with its gap. Under: the heights
// one after another, 8 under the label and 6 between values, and the widest.
//@re D SwiftUI GroupedFormRowLayout.preferredSize
Size GroupedFormRowLayout::SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext&) const {
    const Arrangement row = Arrange(proposal.width, children);
    double width = 0.0, height = 0.0;
    for (std::size_t i = 0; i < row.entries.size(); ++i) {
        const Entry& entry = row.entries[i];
        if (row.beside) {
            width += entry.size.width + (i > 0 ? Gap : 0.0);
            height = std::max(height, entry.yOffset + entry.size.height - entry.reduced);
        } else {
            width = std::max(width, entry.size.width);
            height += entry.size.height + (i == 0 ? 0.0 : i == 1 ? UnderLabel : UnderValue);
        }
    }
    if (proposal.width && std::isfinite(*proposal.width)) width = std::max(width, *proposal.width);
    return {width, height};
}

// Under its label a single value is at the trailing edge, several at the leading one, from the bottom up.
//@re D SwiftUI GroupedFormRowLayout.Cache.place(subviews:in:)
std::vector<Placement> GroupedFormRowLayout::Place(const Rect& bounds, const ProposedSize&, std::span<LayoutChild* const> children, const LayoutContext&) const {
    const Arrangement row = Arrange(bounds.width, children);
    std::vector<Placement> out(children.size());
    double offset = 0.0;
    for (std::size_t i = row.entries.size(); i-- > 0;) {
        const Size size = row.entries[i].size;
        const ProposedSize exact{size.width, size.height};
        if (i == 0) {
            out[i] = {{bounds.x, bounds.y, size.width, size.height}, exact};
        } else if (row.beside) {
            out[i] = {{bounds.x + bounds.width - offset - size.width, bounds.y + row.entries[i].yOffset, size.width, size.height}, exact};
            offset += size.width + Gap;
        } else {
            const double x = row.entries.size() > 2 ? bounds.x : bounds.x + bounds.width - size.width;
            out[i] = {{x, bounds.y + bounds.height - offset - size.height, size.width, size.height}, exact};
            offset += size.height + UnderValue;
        }
    }
    return out;
}

} // namespace Glassier::Runtime
