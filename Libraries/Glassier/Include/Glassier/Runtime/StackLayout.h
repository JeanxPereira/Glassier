#pragma once

#include <Glassier/Runtime/Spacing.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <typeindex>
#include <typeinfo>
#include <vector>

// SwiftUI's HStack / VStack layout (StackLayout and its UnmanagedImplementation in SwiftUICore, 26B131): a stack proposes to
// its children, sizes itself from their answers and places them. Read in full: makeChildren, placeChildren, sizeChildren and
// its two strategies, prioritize (the order flexible children are offered space in), resize, commitPlacements,
// proposalWhenPlacing and spacing. There is no rounding in any of them. The frames are given left to right; right to left the Graph mirrors them
// in the bounds, which is what commitPlacements' branch comes to (from maxX, each child its distance and its width before the last).
//
// Open seams (not read, not carried):
// - TrailingOverflowResize: resizeAnyChildrenWithTrailingOverflow runs only for a layout whose
//   resizeChildrenWithTrailingOverflow is true; HVStack's is false (0x19092aa28), so it is not ported.
namespace Glassier::Runtime {

// A proposal: each dimension a length, or nil (unspecified).
struct ProposedSize {
    std::optional<double> width, height;
    std::optional<double> operator[](Axis axis) const { return axis == Axis::Horizontal ? width : height; }
};

// The text guides: SwiftUI's of that name (VerticalAlignment.firstTextBaseline, .firstTextLineCenter, .lastTextBaseline). A program's own are other
// values of either type: NewVerticalAlignment and NewHorizontalAlignment.
enum class VerticalAlignment : std::uint8_t { Top, Center, Bottom, FirstTextBaseline, FirstTextLineCenter, LastTextBaseline };
enum class HorizontalAlignment : std::uint8_t { Leading, Center, Trailing };

// An alignment guide: a position along `axis` within a view (Vertical: a y, Horizontal: an x).
struct AlignmentKey {
    Axis axis;
    std::uint8_t guide; // 0 top / leading, 1 centre, 2 bottom / trailing; vertical only: 3 first text baseline, 4 first text line centre, 5 last text baseline; from 16 on a program's own
    static AlignmentKey Vertical(VerticalAlignment a) { return {Axis::Vertical, static_cast<std::uint8_t>(a)}; }
    static AlignmentKey Horizontal(HorizontalAlignment a) { return {Axis::Horizontal, static_cast<std::uint8_t>(a)}; }
    friend bool operator==(AlignmentKey, AlignmentKey) = default;
};

// AlignmentID.defaultValue(in:), for a view of `size` that states no guide.
double DefaultAlignmentValue(AlignmentKey key, Size size);

// AlignmentID._combineExplicit(childValue:_:into:): what a container's guide becomes with the `index`th explicit value of its children: the
// least for the first text baseline and the first text line's centre, the greatest for the last text baseline, the mean for the others.
void CombineExplicit(AlignmentKey key, double childValue, std::size_t index, std::optional<double>& value);

// The values a view carries for the container it is in (Element::Trait), by the type of their key.
using TraitValues = std::map<std::type_index, std::shared_ptr<const void>>;

namespace Detail {

//@own: a key's value among an element's traits, null where it has none
template <class K>
const typename K::Value* TraitIn(const TraitValues* traits) {
    if (traits == nullptr) return nullptr;
    const auto it = traits->find(typeid(K));
    return it == traits->end() ? nullptr : static_cast<const typename K::Value*>(it->second.get());
}

} // namespace Detail

// What a stack asks of a child: SwiftUI's LayoutComputer, as far as StackLayout uses it.
class LayoutChild {
public:
    virtual ~LayoutChild() = default;
    // The child's size for `proposal` (LayoutProxy.dimensions(in:)).
    virtual Size SizeThatFits(const ProposedSize& proposal) = 0;
    // LayoutEngine.lengthThatFits(_:in:): one side of SizeThatFits, unless a child knows better.
    virtual double LengthThatFits(const ProposedSize& proposal, Axis axis);
    // LayoutEngine.layoutPriority(): 0 unless a child says otherwise.
    virtual double LayoutPriority();
    // The minimum distances the child asks of its neighbours (a leaf's: Spacing.init()).
    virtual Spacing GetSpacing();
    // The child's explicit value of an alignment guide at `size` (LayoutEngine.explicitAlignment(_:at:)): none unless a child states one.
    virtual std::optional<double> ExplicitAlignment(AlignmentKey key, Size size);
    // The child's value of an alignment guide at `size`: an explicit guide, or the guide's default value.
    virtual double AlignmentValue(AlignmentKey key, Size size);
    // What the child carries for its container (LayoutSubview's subscript of a LayoutValueKey); null where it has nothing of the key.
    virtual const void* Carried(std::type_index) const { return nullptr; }
    template <class K>
    const typename K::Value* Trait() const {
        return static_cast<const typename K::Value*>(Carried(typeid(K)));
    }
};

// ViewDimensions: a view's size and its guides, as alignmentGuide(_:computeValue:) and an alignment of a program's own are told them.
class ViewDimensions {
public:
    ViewDimensions(LayoutChild* child, Size size) : width(size.width), height(size.height), child_(child) {}
    // The guide the view states, or its default.
    double operator[](HorizontalAlignment guide) const { return At(AlignmentKey::Horizontal(guide)); }
    double operator[](VerticalAlignment guide) const { return At(AlignmentKey::Vertical(guide)); }
    // The guide the view states; none where it states none.
    std::optional<double> Explicit(HorizontalAlignment guide) const { return Stated(AlignmentKey::Horizontal(guide)); }
    std::optional<double> Explicit(VerticalAlignment guide) const { return Stated(AlignmentKey::Vertical(guide)); }
    const double width, height;

private:
    double At(AlignmentKey key) const;
    std::optional<double> Stated(AlignmentKey key) const;
    LayoutChild* child_;   // none: a view that states nothing
};

// An AlignmentID of a program's own: a guide that is `defaultValue` in a view that states no other (Element::AlignmentGuide). Made once, as a
// constant of the program.
VerticalAlignment NewVerticalAlignment(std::function<double(const ViewDimensions&)> defaultValue);
HorizontalAlignment NewHorizontalAlignment(std::function<double(const ViewDimensions&)> defaultValue);

// StackLayout.UnmanagedImplementation.proposalWhenPlacing(in:): the proposal a stack placed at `size` after `proposal` places its
// children with. The major dimension stays as proposed; a nil minor one becomes the placed size's.
ProposedSize ProposalWhenPlacing(Axis majorAxis, Size size, const ProposedSize& proposal);

class StackLayout {
public:
    // `spacing` nil: each pair of neighbours is spaced by their Spacing (else Spacing.defaultValue).
    StackLayout(Axis majorAxis, AlignmentKey minorAlignment, std::optional<double> spacing, LayoutDirection direction = LayoutDirection::LeftToRight);

    // HVStack.makeCache / updateCache: the children, in order; their spacing and priorities are read now.
    void Update(std::vector<LayoutChild*> children);

    // HVStack.sizeThatFits(proposal:subviews:cache:).
    Size SizeThatFits(const ProposedSize& proposal);

    // HVStack.placeSubviews: the children's frames in `bounds`, in their order.
    const std::vector<Rect>& PlaceSubviews(const Rect& bounds, const ProposedSize& proposal);

    // The proposal each child was last sized with (its ViewDimensions' proposal), in their order: what it is placed with.
    std::vector<ProposedSize> ChildProposals() const;

    // StackLayout.explicitAlignment(_:in:proposal:): the guides its children state, each at its place, together; none if none states one.
    std::optional<double> ExplicitAlignment(AlignmentKey key, Size size);

    // HVStack.spacing(subviews:cache:): the stack's own Spacing, from its children's.
    Spacing GetSpacing() const;

    Axis MajorAxis() const { return majorAxis_; }

private:
    struct Geometry {
        double x, y, width, height;
        ProposedSize proposal;
    };
    struct Child {
        LayoutChild* proxy;
        double layoutPriority;
        std::optional<double> majorMin;  // the major length for a major proposal of 0
        std::optional<double> majorMax;  // the major length for an infinite major proposal
        double distanceToPrevious;
        std::size_t fittingOrder;        // a permutation of the children: the order they are offered space in
        std::optional<Geometry> geometry;
    };

    void MakeChildren();
    void PlaceChildren(const ProposedSize& proposal);
    void PlaceChildren1(const ProposedSize& proposal);
    void SizeChildren(const ProposedSize& proposal);
    void SizeChildrenUsingMajorAxisProposal(std::optional<double> major, std::optional<double> minor);
    void SizeChildrenGenerallyWithConcreteMajorProposal(const ProposedSize& proposal);
    void Prioritize(const ProposedSize& proposal);
    bool FitsBefore(std::size_t x, std::size_t y, const ProposedSize& proposal);
    double MajorAxisLength(std::size_t child, double majorProposal, const ProposedSize& proposal);
    void Resize(Child& child, const ProposedSize& proposal);
    ProposedSize ChildProposal(double major, std::optional<double> minor) const;

    Axis majorAxis_;
    AlignmentKey minorAlignment_;
    std::optional<double> uniformSpacing_;
    LayoutDirection direction_;
    double internalSpacing_ = 0.0;
    ProposedSize lastProposedSize_;
    Size stackSize_{};
    std::vector<LayoutChild*> proxies_;
    std::vector<Child> children_;
    std::vector<Rect> placements_;
};

} // namespace Glassier::Runtime
