#include <Glassier/Runtime/StackLayout.h>

#include <cmath>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace Glassier::Runtime {

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

// StackLayoutOptimizations.isEnabled: the feature flag SwiftUI/StackLayoutOptimizations, FeatureComplete with no Enabled key in
// the system volume's FeatureFlags/Domain/SwiftUI.plist (26B131), so on.
//@re D SwiftUICore one-time initialization function for isEnabled
constexpr bool StackLayoutOptimizations() {
    return true;
}

// prioritize sorts in place up to this many children; past it, a copy with the library's stable sort (slowPath, 0x191140c3c).
//@re D SwiftUICore StackLayout.UnmanagedImplementation.prioritize(_:proposedSize:)
constexpr std::size_t kInsertionSortLimit() {
    return 32;
}

//@own: two optional lengths are the same proposal when both are nil or both are equal (Swift's Optional<CGFloat> ==)
bool SameLength(std::optional<double> a, std::optional<double> b) {
    if (!a || !b) return a.has_value() == b.has_value();
    return *a == *b;
}

//@re D CoreGraphics CGRectIsNull
bool IsNull(double x, double y) {
    return x == kInfinity || y == kInfinity;
}

//@own: one side of a size
double Along(Size size, Axis axis) {
    return axis == Axis::Horizontal ? size.width : size.height;
}

//@own: the other axis
Axis Other(Axis axis) {
    return axis == Axis::Horizontal ? Axis::Vertical : Axis::Horizontal;
}

constexpr std::size_t kFirstOwn = 16;   // the guides from here on are the program's

struct OwnGuides {
    std::mutex lock;
    std::vector<std::function<double(const ViewDimensions&)>> defaults;
};

//@own: the program's guides, by the order they were made in
OwnGuides& Guides() {
    static OwnGuides guides;
    return guides;
}

//@own: a guide's value more; each axis reads only its own, so both count on
std::uint8_t NewGuide(std::function<double(const ViewDimensions&)> defaultValue) {
    OwnGuides& guides = Guides();
    const std::scoped_lock hold(guides.lock);
    if (guides.defaults.size() > std::numeric_limits<std::uint8_t>::max() - kFirstOwn) throw std::length_error("no more alignment guides");
    guides.defaults.push_back(std::move(defaultValue));
    return static_cast<std::uint8_t>(kFirstOwn + guides.defaults.size() - 1);
}

//@own: what a program's guide is by default
std::function<double(const ViewDimensions&)> OwnDefault(std::uint8_t guide) {
    OwnGuides& guides = Guides();
    const std::scoped_lock hold(guides.lock);
    return guides.defaults.at(guide - kFirstOwn);
}

} // namespace

//@own: see the header
VerticalAlignment NewVerticalAlignment(std::function<double(const ViewDimensions&)> defaultValue) { return static_cast<VerticalAlignment>(NewGuide(std::move(defaultValue))); }
//@own: see the header
HorizontalAlignment NewHorizontalAlignment(std::function<double(const ViewDimensions&)> defaultValue) { return static_cast<HorizontalAlignment>(NewGuide(std::move(defaultValue))); }

//@re D SwiftUICore ViewDimensions.subscript.getter
double ViewDimensions::At(AlignmentKey key) const { return child_ ? child_->AlignmentValue(key, {width, height}) : DefaultAlignmentValue(key, {width, height}); }
//@re D SwiftUICore ViewDimensions.subscript.getter
std::optional<double> ViewDimensions::Stated(AlignmentKey key) const { return child_ ? child_->ExplicitAlignment(key, {width, height}) : std::nullopt; }

//@re D SwiftUICore AlignmentID.defaultValue(in:)
double DefaultAlignmentValue(AlignmentKey key, Size size) {
    // Top and Leading: 0 (0x190720430); Center: half the side (0x190da4d70, 0x190da4d10); Bottom and Trailing: the side
    // (0x190425e0c, 0x190da4d20). FirstTextBaseline shares Bottom's witness (0x190425e0c lists both: the side); FirstTextLineCenter's
    // (0x190425e14) is VerticalAlignment.center's: half the side.
    if (key.guide >= kFirstOwn) return OwnDefault(key.guide)(ViewDimensions(nullptr, size));
    const double side = Along(size, key.axis);
    if (key.guide == 0) return 0.0;
    if (key.guide == 1 || key.guide == 4) return side * 0.5;
    return side;
}

// FirstTextBaseline and FirstTextLineCenter share one witness (0x190425de0), LastTextBaseline has its own (0x190da4d80), the others take the protocol's (0x190da3d7c).
//@re D SwiftUICore static AlignmentID._combineExplicit(childValue:_:into:)
void CombineExplicit(AlignmentKey key, double childValue, std::size_t index, std::optional<double>& value) {
    if (key == AlignmentKey::Vertical(VerticalAlignment::FirstTextBaseline) || key == AlignmentKey::Vertical(VerticalAlignment::FirstTextLineCenter)) {
        value = std::min(childValue, value.value_or(kInfinity));
        return;
    }
    if (key == AlignmentKey::Vertical(VerticalAlignment::LastTextBaseline)) {
        value = std::max(childValue, value.value_or(-kInfinity));
        return;
    }
    const double n = static_cast<double>(index);
    value = (childValue + value.value_or(childValue) * n) / (n + 1.0);
}

//@re D SwiftUICore LayoutEngine.lengthThatFits(_:in:)
double LayoutChild::LengthThatFits(const ProposedSize& proposal, Axis axis) {
    return Along(SizeThatFits(proposal), axis);
}

//@re D SwiftUICore LayoutEngine.layoutPriority()
double LayoutChild::LayoutPriority() {
    return 0.0;
}

//@re D SwiftUICore LeafViewLayout.spacing()
Spacing LayoutChild::GetSpacing() {
    return Spacing::Leaf();
}

//@re D SwiftUICore LayoutEngine.explicitAlignment(_:at:)
std::optional<double> LayoutChild::ExplicitAlignment(AlignmentKey, Size) {
    return std::nullopt;
}

//@re D SwiftUICore ViewDimensions.subscript.getter
double LayoutChild::AlignmentValue(AlignmentKey key, Size size) {
    if (const std::optional<double> explicitValue = ExplicitAlignment(key, size)) return *explicitValue;
    if (key.guide >= kFirstOwn) return OwnDefault(key.guide)(ViewDimensions(this, size));
    return DefaultAlignmentValue(key, size);
}

//@re D SwiftUICore StackLayout.UnmanagedImplementation.proposalWhenPlacing(in:)
ProposedSize ProposalWhenPlacing(Axis majorAxis, Size size, const ProposedSize& proposal) {
    ProposedSize out = proposal;
    if (majorAxis == Axis::Horizontal) {
        if (!out.height) out.height = size.height;
    } else {
        if (!out.width) out.width = size.width;
    }
    return out;
}

//@re D SwiftUICore HVStack.makeCache(subviews:)
StackLayout::StackLayout(Axis majorAxis, AlignmentKey minorAlignment, std::optional<double> spacing, LayoutDirection direction)
    : majorAxis_(majorAxis), minorAlignment_(minorAlignment), uniformSpacing_(spacing), direction_(direction) {
    lastProposedSize_ = {-kInfinity, -kInfinity};
}

//@re D SwiftUICore HVStack.updateCache(_:subviews:)
void StackLayout::Update(std::vector<LayoutChild*> children) {
    proxies_ = std::move(children);
    internalSpacing_ = 0.0;
    lastProposedSize_ = {-kInfinity, -kInfinity};
    stackSize_ = {};
    children_.clear();
    MakeChildren();
}

//@re D SwiftUICore StackLayout.makeChildren()
void StackLayout::MakeChildren() {
    internalSpacing_ = 0.0;
    double total = 0.0;
    for (std::size_t i = 0; i < proxies_.size(); ++i) {
        double distance = 0.0;
        if (i != 0) {
            if (uniformSpacing_) {
                distance = *uniformSpacing_;
            } else {
                const Spacing before = proxies_[i - 1]->GetSpacing();
                const Spacing after = proxies_[i]->GetSpacing();
                distance = before.DistanceToSuccessorView(majorAxis_, direction_, after).value_or(DefaultSpacing(majorAxis_));
            }
            total += distance;
            internalSpacing_ = total;
        }
        children_.push_back({proxies_[i], proxies_[i]->LayoutPriority(), std::nullopt, std::nullopt, distance, i, std::nullopt});
    }
}

//@re D SwiftUICore HVStack.sizeThatFits(proposal:subviews:cache:)
Size StackLayout::SizeThatFits(const ProposedSize& proposal) {
    PlaceChildren(proposal);
    return stackSize_;
}

//@re D SwiftUICore StackLayout.UnmanagedImplementation.placeChildren(in:)
void StackLayout::PlaceChildren(const ProposedSize& proposal) {
    if (SameLength(lastProposedSize_.width, proposal.width) && SameLength(lastProposedSize_.height, proposal.height)) return;
    if (children_.empty()) return;
    PlaceChildren1(proposal);
    lastProposedSize_ = proposal;
}

//@re D SwiftUICore StackLayout.UnmanagedImplementation.placeChildren1(in:minorProposalForChild:)
void StackLayout::PlaceChildren1(const ProposedSize& proposal) {
    SizeChildren(proposal);
    const bool horizontal = majorAxis_ == Axis::Horizontal;
    double lowest = 0.0, highest = 0.0;
    for (const Child& child : children_) {
        const Geometry& g = *child.geometry;
        double lo = 0.0, hi = 0.0;
        if (!IsNull(g.x, g.y)) {
            const double origin = horizontal ? g.y : g.x;
            const double end = origin + (horizontal ? g.height : g.width);
            const double a = end >= origin ? origin : end;
            const double b = origin <= end ? end : origin;
            if (a <= b) {
                lo = a;
                hi = b;
            }
        }
        if (lo < lowest) lowest = lo;
        if (highest <= hi) highest = hi;
    }
    double running = 0.0;
    for (Child& child : children_) {
        Geometry& g = *child.geometry;
        const double position = running + child.distanceToPrevious;
        if (!std::isnan(position)) (horizontal ? g.x : g.y) = position;
        double& minor = horizontal ? g.y : g.x;
        const double shifted = minor - lowest;
        if (!std::isnan(shifted)) minor = shifted;
        running = position + (horizontal ? g.width : g.height);
    }
    if (horizontal) stackSize_ = {running, highest - lowest};
    else stackSize_ = {highest - lowest, running};
}

//@re D SwiftUICore StackLayout.UnmanagedImplementation.sizeChildren(in:minorProposalForChild:)
void StackLayout::SizeChildren(const ProposedSize& proposal) {
    const std::optional<double> major = proposal[majorAxis_];
    const std::optional<double> minor = proposal[Other(majorAxis_)];
    if (!major) {
        SizeChildrenUsingMajorAxisProposal(major, minor);
        return;
    }
    if (StackLayoutOptimizations()) {
        if (*major == 0.0) {
            if (internalSpacing_ < 0.0) SizeChildrenGenerallyWithConcreteMajorProposal(proposal);
            else SizeChildrenUsingMajorAxisProposal(major, minor);
            return;
        }
        if (*major == kInfinity) {
            SizeChildrenUsingMajorAxisProposal(major, minor);
            return;
        }
    }
    SizeChildrenGenerallyWithConcreteMajorProposal(proposal);
}

//@re D SwiftUICore StackLayout.UnmanagedImplementation.sizeChildrenUsingMajorAxisProposal(_:minorProposalForChild:)
void StackLayout::SizeChildrenUsingMajorAxisProposal(std::optional<double> major, std::optional<double> minor) {
    for (Child& child : children_) {
        ProposedSize p;
        if (majorAxis_ == Axis::Horizontal) p = {major, minor};
        else p = {minor, major};
        Resize(child, p);
    }
}

//@re D SwiftUICore StackLayout.UnmanagedImplementation.sizeChildrenGenerallyWithConcreteMajorProposal(in:minorProposalForChild:)
void StackLayout::SizeChildrenGenerallyWithConcreteMajorProposal(const ProposedSize& proposal) {
    Prioritize(proposal);
    const std::optional<double> minor = proposal[Other(majorAxis_)];
    const std::size_t n = children_.size();
    double remaining = *proposal[majorAxis_] - internalSpacing_;
    std::size_t i = 0;
    while (i < n) {
        const std::size_t first = children_[i].fittingOrder;
        const double priority = children_[first].layoutPriority;
        std::size_t j = i;
        while (j < n && children_[children_[j].fittingOrder].layoutPriority == priority) ++j;
        double minimums = 0.0;
        if (first == children_[0].fittingOrder) {
            for (std::size_t k = j; k < n; ++k) minimums += *children_[children_[k].fittingOrder].majorMin;
            remaining -= minimums;
        } else {
            for (std::size_t k = i; k < j; ++k) minimums += *children_[children_[k].fittingOrder].majorMin;
            remaining += minimums;
        }
        std::size_t left = j - i;
        for (std::size_t k = i; k < j; ++k, --left) {
            double share = remaining / static_cast<double>(left);
            if (share <= 0.0) share = 0.0;
            Child& child = children_[children_[k].fittingOrder];
            Resize(child, ChildProposal(share, minor));
            const double next = remaining - (majorAxis_ == Axis::Horizontal ? child.geometry->width : child.geometry->height);
            remaining = std::isfinite(next) ? next : (std::isnan(next) ? remaining : next);
        }
        i = j;
    }
}

//@own: a child's proposal from its major length and the stack's minor proposal
ProposedSize StackLayout::ChildProposal(double major, std::optional<double> minor) const {
    if (majorAxis_ == Axis::Horizontal) return {major, minor};
    return {minor, major};
}

//@re D SwiftUICore majorAxisLength #1 (ofChild:forMajorProposal:) in StackLayout.UnmanagedImplementation.prioritize(_:proposedSize:)
double StackLayout::MajorAxisLength(std::size_t child, double majorProposal, const ProposedSize& proposal) {
    return children_[child].proxy->LengthThatFits(ChildProposal(majorProposal, proposal[Other(majorAxis_)]), majorAxis_);
}

//@re D SwiftUICore StackLayout.UnmanagedImplementation.prioritize(_:proposedSize:)
void StackLayout::Prioritize(const ProposedSize& proposal) {
    // The order of the last sort still holds when the minor proposal is the same and the last major one was concrete (neither
    // nil, nor 0 with no negative spacing, nor infinite: those sized every child without a sort).
    const Axis minorAxis = Other(majorAxis_);
    if (SameLength(lastProposedSize_[minorAxis], proposal[minorAxis])) {
        const std::optional<double> lastMajor = lastProposedSize_[majorAxis_];
        if (lastMajor) {
            if (!StackLayoutOptimizations()) return;
            if (*lastMajor == 0.0) {
                if (internalSpacing_ < 0.0) return;
            } else if (*lastMajor != kInfinity) {
                return;
            }
        }
    }
    for (Child& child : children_) {
        child.majorMin.reset();
        child.majorMax.reset();
    }
    const std::size_t n = children_.size();
    if (n > kInsertionSortLimit()) {
        std::vector<std::size_t> order;
        for (const Child& child : children_) order.push_back(child.fittingOrder);
        std::stable_sort(order.begin(), order.end(), [&](std::size_t x, std::size_t y) { return FitsBefore(x, y, proposal); });
        for (std::size_t i = 0; i < n; ++i) children_[i].fittingOrder = order[i];
    }
    for (std::size_t i = 1; i < n && n <= kInsertionSortLimit(); ++i) {
        const std::size_t x = children_[i].fittingOrder;
        std::size_t at = i;
        while (at > 0) {
            const std::size_t y = children_[at - 1].fittingOrder;
            if (!FitsBefore(x, y, proposal)) break;
            children_[at].fittingOrder = y;
            --at;
        }
        children_[at].fittingOrder = x;
    }
    // Every child below the top priority needs its minimum (the general sizing hands it back to the space).
    const double top = children_[children_[0].fittingOrder].layoutPriority;
    for (std::size_t k = n; k-- > 0;) {
        Child& child = children_[children_[k].fittingOrder];
        if (child.layoutPriority == top) break;
        if (!child.majorMin) child.majorMin = MajorAxisLength(children_[k].fittingOrder, 0.0, proposal);
    }
}

// Whether child `x` is offered space before child `y`: a higher priority first; at the same priority the less flexible (the
// smaller span between its lengths for 0 and for infinity), between two unbounded ones the larger minimum, and otherwise the
// one that came first.
//@re D SwiftUICore StackLayout.UnmanagedImplementation.prioritize(_:proposedSize:)
bool StackLayout::FitsBefore(std::size_t x, std::size_t y, const ProposedSize& proposal) {
    Child& cx = children_[x];
    Child& cy = children_[y];
    if (cy.layoutPriority < cx.layoutPriority) return true;
    if (cx.layoutPriority < cy.layoutPriority) return false;
    auto max = [&](std::size_t c) {
        if (!children_[c].majorMax) children_[c].majorMax = MajorAxisLength(c, kInfinity, proposal);
        return *children_[c].majorMax;
    };
    auto min = [&](std::size_t c) {
        if (!children_[c].majorMin) children_[c].majorMin = MajorAxisLength(c, 0.0, proposal);
        return *children_[c].majorMin;
    };
    if (StackLayoutOptimizations()) {
        const double yMax = max(y);
        if (yMax == kInfinity) {
            if (max(x) != kInfinity) return true;
        } else {
            if (yMax == min(y) && y < x) return false;
            if (max(x) == kInfinity) return false;
        }
    }
    const double xMin = min(x), xMax = max(x), yMin = min(y), yMax = max(y);
    const double fx = xMax - xMin, fy = yMax - yMin;
    const bool tie = !(x >= y); // the one that came first goes first
    double bound = kInfinity;
    if (fx == kInfinity) {
        bound = fy;
        if (fy == kInfinity) {
            if (xMin > yMin) return true;
            if (-yMin < -xMin) return false;
            return tie;
        }
    } else if (fy != kInfinity) {
        bound = fy;
        if (fx == fy) return tie;
    }
    if (fx < bound) return true;
    if (fy != kInfinity && fx != kInfinity && fy == fx) return tie;
    if (fy < fx) return false;
    return tie;
}

//@re D SwiftUICore StackLayout.UnmanagedImplementation.resize(_:proposal:proxy:)
void StackLayout::Resize(Child& child, const ProposedSize& proposal) {
    const Size size = child.proxy->SizeThatFits(proposal);
    double guide = child.proxy->AlignmentValue(minorAlignment_, size);
    if (std::isnan(guide)) guide = kInfinity;
    const double offset = -guide;
    if (majorAxis_ == Axis::Horizontal) child.geometry = Geometry{0.0, offset, size.width, size.height, proposal};
    else child.geometry = Geometry{offset, 0.0, size.width, size.height, proposal};
}

//@re D SwiftUICore StackLayout.UnmanagedImplementation.commitPlacements(in:proposedSize:)
const std::vector<Rect>& StackLayout::PlaceSubviews(const Rect& bounds, const ProposedSize& proposal) {
    PlaceChildren(ProposalWhenPlacing(majorAxis_, {bounds.width, bounds.height}, proposal));
    placements_.clear();
    double cursor = majorAxis_ == Axis::Vertical ? bounds.y : bounds.x;
    for (const Child& child : children_) {
        const Geometry& g = *child.geometry;
        Rect r{g.x, g.y, g.width, g.height};
        const double start = cursor + child.distanceToPrevious;
        if (majorAxis_ == Axis::Vertical) {
            if (!std::isnan(start)) r.y = start;
            r.x += bounds.x;
            cursor = start + g.height;
        } else {
            r.y += bounds.y;
            if (!std::isnan(start)) r.x = start;
            cursor = start + g.width;
        }
        placements_.push_back(r);
    }
    return placements_;
}

//@re D SwiftUICore StackLayout.UnmanagedImplementation.explicitAlignment(_:at:)
std::optional<double> StackLayout::ExplicitAlignment(AlignmentKey key, Size size) {
    PlaceChildren(ProposalWhenPlacing(majorAxis_, size, lastProposedSize_));
    std::optional<double> value;
    std::size_t stated = 0;
    for (const Child& child : children_) {
        if (!child.geometry) continue;
        const Geometry& g = *child.geometry;
        if (const std::optional<double> guide = child.proxy->ExplicitAlignment(key, {g.width, g.height}))
            CombineExplicit(key, *guide + (key.axis == Axis::Horizontal ? g.x : g.y), stated++, value);
    }
    return value;
}

//@own: the proposals kept by resize, for the caller to place each child with
std::vector<ProposedSize> StackLayout::ChildProposals() const {
    std::vector<ProposedSize> out;
    for (const Child& child : children_) out.push_back(child.geometry ? child.geometry->proposal : ProposedSize{});
    return out;
}

//@re D SwiftUICore StackLayout.UnmanagedImplementation.spacing()
Spacing StackLayout::GetSpacing() const {
    Spacing spacing = proxies_.empty() ? Spacing::Zero() : Spacing::Empty();
    const bool vertical = majorAxis_ == Axis::Vertical;
    const std::uint8_t minorEdges = vertical ? (EdgeSet::Leading | EdgeSet::Trailing) : (EdgeSet::Top | EdgeSet::Bottom);
    for (std::size_t i = 0; i < proxies_.size(); ++i) {
        std::uint8_t edges = minorEdges;
        if (i == 0) edges |= vertical ? EdgeSet::Top : EdgeSet::Leading;
        if (i == proxies_.size() - 1) edges |= vertical ? EdgeSet::Bottom : EdgeSet::Trailing;
        spacing.Incorporate(ToAbsolute(edges, LayoutDirection::LeftToRight), proxies_[i]->GetSpacing());
    }
    return spacing;
}

} // namespace Glassier::Runtime
