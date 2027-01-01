#pragma once

#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/StackLayout.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

// SwiftUI's layouts other than the stacks (SwiftUICore and SwiftUI, 26B131), as the Runtime's Graph runs them: padding, the two frames, ZStack,
// overlay and background, offset, aspectRatio, ViewThatFits, Spacer, ScrollView and safeAreaBar. Each is a LayoutSpec: it sizes itself from its children's
// answers and places them. Notes in Glassier-Evidence: SwiftUICore\LayoutModifiers26B131.md, SwiftUICore\TextSpacing26B131.md (the spacing a
// layout states), SwiftUI\LazyGrid26B131.md, SwiftUI\ScrollViewLayout26B131.md. None of them rounds a frame: SwiftUI rounds no origin or length
// in these layouts, except the two places said below.
//
// Right to left: a layout places its children as if left to right and the Graph mirrors them in the layout's bounds, as SwiftUI's containers do
// where they commit a placement (x becomes minX + maxX of the bounds - maxX of the child, StackLayout's commitPlacements, 0x19113df1c).
//
// Every function follows the branch a program linked against the current SDK takes (the Semantics_vN gates are all met).
//
// Open seams (not read, not carried):
// - ZStackSpacing: what a ZStack states as its spacing (it incorporates its top-priority children's, on edges not read); here their union.
// - ScrollContentRounding: ScrollViewContentFrame rounds the content's frame to the pixel; a layout has no pixel length here, so it does not.
// - InsetBarPlacement: the unit-factor tables that put the bar of a safeAreaBar on its edge (0x19140E5B8...) are not decoded value by value;
//   the bar is at the edge it names and the content at the other end, as childGeometry reads in structure. Whether the content scrolls under
//   the bar (the safe area it is given) is not carried: the content starts below the bar and is clipped there.
// - LazyCellOrigin: a placement's (position, anchor) becomes an origin as position - anchor * size (inferred).
// - SpacerUnknownOrientation: a Spacer outside a stack grows both ways; its spacing in that case is not read.
namespace Glassier::Runtime {

struct EdgeInsets {
    double top = 0.0, leading = 0.0, bottom = 0.0, trailing = 0.0;
    friend bool operator==(const EdgeInsets&, const EdgeInsets&) = default;
};

// A side of a view, as SwiftUI's Edge names it.
enum class Edge : std::uint8_t { Top, Leading, Bottom, Trailing };
enum class HorizontalEdge : std::uint8_t { Leading, Trailing };

struct Alignment {
    HorizontalAlignment horizontal = HorizontalAlignment::Center;
    VerticalAlignment vertical = VerticalAlignment::Center;
    static constexpr Alignment Center() { return {}; }
    static constexpr Alignment Leading() { return {HorizontalAlignment::Leading, VerticalAlignment::Center}; }
    static constexpr Alignment Trailing() { return {HorizontalAlignment::Trailing, VerticalAlignment::Center}; }
    static constexpr Alignment Top() { return {HorizontalAlignment::Center, VerticalAlignment::Top}; }
    static constexpr Alignment Bottom() { return {HorizontalAlignment::Center, VerticalAlignment::Bottom}; }
    static constexpr Alignment TopLeading() { return {HorizontalAlignment::Leading, VerticalAlignment::Top}; }
    static constexpr Alignment TopTrailing() { return {HorizontalAlignment::Trailing, VerticalAlignment::Top}; }
    static constexpr Alignment BottomLeading() { return {HorizontalAlignment::Leading, VerticalAlignment::Bottom}; }
    static constexpr Alignment BottomTrailing() { return {HorizontalAlignment::Trailing, VerticalAlignment::Bottom}; }
    friend bool operator==(Alignment, Alignment) = default;
};

// UnitPoint: a place in a rectangle, (0, 0) its top leading corner and (1, 1) its bottom trailing one.
struct UnitPoint {
    double x = 0.5, y = 0.5;
    static constexpr UnitPoint Center() { return {}; }
    static constexpr UnitPoint Leading() { return {0.0, 0.5}; }
    static constexpr UnitPoint Trailing() { return {1.0, 0.5}; }
    static constexpr UnitPoint Top() { return {0.5, 0.0}; }
    static constexpr UnitPoint Bottom() { return {0.5, 1.0}; }
    static constexpr UnitPoint TopLeading() { return {0.0, 0.0}; }
    static constexpr UnitPoint TopTrailing() { return {1.0, 0.0}; }
    static constexpr UnitPoint BottomLeading() { return {0.0, 1.0}; }
    static constexpr UnitPoint BottomTrailing() { return {1.0, 1.0}; }
    friend bool operator==(UnitPoint, UnitPoint) = default;
};

// Where an alignment is in a unit length: 0 at the start, 1 at the end.
double AlignmentFraction(HorizontalAlignment alignment);
double AlignmentFraction(VerticalAlignment alignment);

// Spacing.reset(_:) (0x190d28d38): every edge in `edges` becomes a leaf edge (its leaf category at 0, nothing else).
Spacing ResetSpacing(Spacing spacing, AbsoluteEdgeSet edges);

// What a layout is told besides its proposal.
struct LayoutContext {
    LayoutDirection direction = LayoutDirection::LeftToRight;
    std::optional<Axis> enclosingAxis;   // the axis of the stack the view is a child of, if it is
    Size container{};                    // the container containerRelativeFrame goes by: the tree's room, or what the scroll view around shows
    EdgeInsets under{};                  // how much of it lies under what insets the safe area, for a scroll view that reached there
};

// A child's frame in its parent's space and the proposal it is placed with.
struct Placement {
    Rect frame;
    ProposedSize proposal;
    bool shown = true;   // false for a child the layout did not choose (ViewThatFits): it is neither drawn nor found
};

// A number of a layout that an inspector shows and changes.
struct LayoutAmount {
    std::string name;
    double value = 0.0;
};

class LayoutSpec {
public:
    virtual ~LayoutSpec() = default;
    virtual Size SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext& context) const = 0;
    // One placement per child, in their order, inside `bounds` (the size this layout was placed at).
    virtual std::vector<Placement> Place(const Rect& bounds, const ProposedSize& proposal, std::span<LayoutChild* const> children,
                                         const LayoutContext& context) const = 0;
    // A unary layout's spacing is its child's unless it says otherwise (UnaryLayout's default).
    virtual Spacing GetSpacing(std::span<LayoutChild* const> children, const LayoutContext& context) const;
    // The child's priority for a unary layout, 0 otherwise.
    virtual double LayoutPriority(std::span<LayoutChild* const> children) const;
    // Who moves the children when the tree is drawn: a scroll view's; none for another.
    virtual Scroller* ScrolledBy() const { return nullptr; }
    // The room its first child is given by the inset at an edge, when that child may go under it; none for another.
    virtual std::optional<EdgeInsets> SafeAreaInset(const Rect&, std::span<LayoutChild* const>, const LayoutContext&) const { return std::nullopt; }
    // Whether it goes on to what insets the safe area at the edges it meets.
    virtual EdgeSet ReachesSafeArea() const { return {}; }   // at which
    // Whether a scroll view in it has what it went under in its margins.
    virtual bool TellsWhatItReached() const { return false; }
    // Whether it goes by the container's size.
    virtual bool ContainerRelative() const { return false; }
    // The child whose guides are the layout's: a unary layout's one, a modifier's own content; none for a layout of several.
    virtual std::optional<std::size_t> GuideChild(std::size_t count) const { return count == 1 ? std::optional<std::size_t>(0) : std::nullopt; }
    // UnaryLayoutEngine.explicitAlignment(_:at:): that child's explicit guide where the layout places it. Of a layout of several, those its children
    // state, each at its place, together (Layout's default).
    virtual std::optional<double> ExplicitAlignment(AlignmentKey key, Size size, std::span<LayoutChild* const> children, const LayoutContext& context) const;
    // Its numbers, and the layout with one of them another.
    virtual std::vector<LayoutAmount> Amounts() const { return {}; }
    virtual std::shared_ptr<const LayoutSpec> With(std::size_t, double) const { return nullptr; }
};

// .padding: `insets` nil takes EnvironmentValues.defaultPadding, EdgeInsets(16, 16, 16, 16); only `edges` (Edge.Set bits) are inset.
class PaddingLayout final : public LayoutSpec {
public:
    PaddingLayout(std::uint8_t edges, std::optional<EdgeInsets> insets) : edges_(edges), insets_(insets) {}
    EdgeInsets EffectiveInsets() const;
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    Spacing GetSpacing(std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<LayoutAmount> Amounts() const override;
    std::shared_ptr<const LayoutSpec> With(std::size_t amount, double value) const override;

private:
    std::uint8_t edges_;
    std::optional<EdgeInsets> insets_;
};

// .frame(width:height:alignment:).
class FrameLayout final : public LayoutSpec {
public:
    FrameLayout(std::optional<double> width, std::optional<double> height, Alignment alignment) : width_(width), height_(height), alignment_(alignment) {}
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    Spacing GetSpacing(std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<LayoutAmount> Amounts() const override;
    std::shared_ptr<const LayoutSpec> With(std::size_t amount, double value) const override;

private:
    std::optional<double> width_, height_;
    Alignment alignment_;
};

// .fixedSize(horizontal:vertical:): a fixed axis is proposed nothing, so the child takes its ideal size on it.
class FixedSizeLayout final : public LayoutSpec {
public:
    FixedSizeLayout(bool horizontal, bool vertical) : horizontal_(horizontal), vertical_(vertical) {}
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;

private:
    ProposedSize ChildProposal(const ProposedSize& proposal) const;
    bool horizontal_, vertical_;
};

struct FlexFrameOptions {
    std::optional<double> minWidth = {}, idealWidth = {}, maxWidth = {}, minHeight = {}, idealHeight = {}, maxHeight = {};
    Alignment alignment = {};
};

// .frame(minWidth:idealWidth:maxWidth:minHeight:idealHeight:maxHeight:alignment:).
class FlexFrameLayout final : public LayoutSpec {
public:
    explicit FlexFrameLayout(FlexFrameOptions options) : o_(options) {}
    ProposedSize ChildProposal(const ProposedSize& proposal) const;
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    Spacing GetSpacing(std::span<LayoutChild* const>, const LayoutContext&) const override;

private:
    FlexFrameOptions o_;
};

// ZStack(alignment:): the children of the highest priority size it; every child is placed on the common alignment point.
class ZStackLayout final : public LayoutSpec {
public:
    explicit ZStackLayout(Alignment alignment) : alignment_(alignment) {}
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    Spacing GetSpacing(std::span<LayoutChild* const>, const LayoutContext&) const override;
    double LayoutPriority(std::span<LayoutChild* const>) const override { return 0.0; }

private:
    Alignment alignment_;
};

// .overlay(alignment:) and .background(alignment:): the primary is sized and placed as it would be alone; the secondary is proposed the
// primary's size and lined up with it on the alignment. `primary` is the index of the primary among the two children (the background is drawn
// first, so it is child 0 and the primary child 1).
class SecondaryLayout final : public LayoutSpec {
public:
    SecondaryLayout(Alignment alignment, std::size_t primary) : alignment_(alignment), primary_(primary) {}
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    Spacing GetSpacing(std::span<LayoutChild* const>, const LayoutContext&) const override;
    double LayoutPriority(std::span<LayoutChild* const>) const override;
    std::optional<std::size_t> GuideChild(std::size_t) const override { return primary_; }

private:
    Alignment alignment_;
    std::size_t primary_;
};

// .offset(x:y:): a translation of the drawing only; the layout around it does not see it.
class OffsetLayout final : public LayoutSpec {
public:
    OffsetLayout(double x, double y) : x_(x), y_(y) {}
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;

private:
    double x_, y_;
};

// .position(x:y:): the view takes the room it is offered and the child's centre is at the point.
class PositionLayout final : public LayoutSpec {
public:
    explicit PositionLayout(Point at) : at_(at) {}
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;

private:
    Point at_;
};

// .alignmentGuide(_:computeValue:): the child states one guide by what `compute` answers; its layout is the child's.
class AlignmentGuideLayout final : public LayoutSpec {
public:
    AlignmentGuideLayout(AlignmentKey key, std::function<double(const ViewDimensions&)> compute) : key_(key), compute_(std::move(compute)) {}
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::optional<double> ExplicitAlignment(AlignmentKey key, Size size, std::span<LayoutChild* const> children, const LayoutContext& context) const override;

private:
    AlignmentKey key_;
    std::function<double(const ViewDimensions&)> compute_;
};

// containerRelativeFrame's lengths: the container's whole one, `span` of `count` equal parts of it `spacing` apart, or what `length` answers for it.
struct ContainerRelativeOptions {
    bool horizontal = true, vertical = false;
    std::optional<int> count = {};
    int span = 1;
    double spacing = 0.0;
    std::function<double(double, Axis)> length = {};
    Alignment alignment = {};
};
// .containerRelativeFrame(_:alignment:) and its forms: a frame as long as the container on some axes (Notes\SwiftUICore\Alignment26B131.md).
// Open seam: ContainerOthers (a navigation column, a tab and a list are containers too; here only the tree's room and a scroll view are).
class ContainerRelativeLayout final : public LayoutSpec {
public:
    explicit ContainerRelativeLayout(ContainerRelativeOptions options) : o_(std::move(options)) {}
    bool ContainerRelative() const override { return true; }
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    Spacing GetSpacing(std::span<LayoutChild* const>, const LayoutContext&) const override;

private:
    FrameLayout Frame(Size container) const;
    ContainerRelativeOptions o_;
};

enum class ContentMode : std::uint8_t { Fit = 0, Fill = 1 };

// .aspectRatio(_:contentMode:), and scaledToFit and scaledToFill with no ratio: the child is proposed the largest (fit) or the smallest (fill)
// size of the ratio in the proposal, and is centred. A nil ratio is the child's own, its ideal size's.
class AspectRatioLayout final : public LayoutSpec {
public:
    AspectRatioLayout(std::optional<double> ratio, ContentMode mode) : ratio_(ratio), mode_(mode) {}
    ProposedSize SpaceOffered(const ProposedSize& proposal, LayoutChild& child) const;
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;

private:
    std::optional<double> ratio_;
    ContentMode mode_;
};

// ViewThatFits(in:): the first child whose ideal size on the constrained axes is within the proposal, else the last.
class ViewThatFitsLayout final : public LayoutSpec {
public:
    ViewThatFitsLayout(bool horizontal, bool vertical) : horizontal_(horizontal), vertical_(vertical) {}
    std::size_t Choose(const ProposedSize& proposal, std::span<LayoutChild* const> children) const;
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    double LayoutPriority(std::span<LayoutChild* const>) const override { return 0.0; }
    std::optional<double> ExplicitAlignment(AlignmentKey key, Size size, std::span<LayoutChild* const> children, const LayoutContext& context) const override;

private:
    bool horizontal_, vertical_;
};

// Spacer(minLength:): minLength nil is Spacing.defaultValue, 8. Its priority is the lowest there is (0x190919dbc): it has what the others leave.
class SpacerLayout final : public LayoutSpec {
public:
    explicit SpacerLayout(std::optional<double> minLength) : minLength_(minLength) {}
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override { return {}; }
    Spacing GetSpacing(std::span<LayoutChild* const>, const LayoutContext&) const override;
    double LayoutPriority(std::span<LayoutChild* const>) const override { return -std::numeric_limits<double>::infinity(); }

private:
    std::optional<double> minLength_;
};

struct GridItem {
    enum class Kind : std::uint8_t { Fixed = 0, Flexible = 1, Adaptive = 2 };
    Kind kind = Kind::Flexible;
    double a = 10.0;   // fixed: the width; flexible and adaptive: the minimum
    double b = std::numeric_limits<double>::infinity();   // flexible and adaptive: the maximum
    std::optional<double> spacing = {};        // nil: Spacing.defaultValue, 8
    std::optional<Alignment> alignment = {};   // nil: the grid's alignment across, centred in the row
    static GridItem Fixed(double width) { return {Kind::Fixed, width, width, {}, {}}; }
    static GridItem Flexible(double minimum = 10.0, double maximum = std::numeric_limits<double>::infinity()) { return {Kind::Flexible, minimum, maximum, {}, {}}; }
    static GridItem Adaptive(double minimum, double maximum = std::numeric_limits<double>::infinity()) { return {Kind::Adaptive, minimum, maximum, {}, {}}; }
};

// A column of a lazy grid (a row of a horizontal one): its origin and width across the grid, and the unit point a cell is anchored at in it,
// across the grid and along it.
struct GridColumn {
    double origin, width;
    double anchorAcross, anchorAlong;
};

// HVGrid.minorGeometry (0x19b8edad8): the columns of `items` in `width`, shifted by the slack times the grid's alignment (0 at the start).
std::vector<GridColumn> GridColumns(std::span<const GridItem> items, double alignment, double width, Axis across = Axis::Horizontal);

// ScrollView(axes) on macOS (SystemScrollView over an NSScrollView): the content is proposed nil on the scrolled axes and placed at the
// top-leading corner of the area left by the margins (0 by default), the full width on an axis that does not scroll. What it is scrolled by is its
// Scroller's: it moves the drawing, not the layout. `underTop` is what lies over the tree's top edge (UnderTopBarKey): a scroll view that begins
// at that edge has it in its margins.
class ScrollViewLayout final : public LayoutSpec {
public:
    ScrollViewLayout(bool horizontal, bool vertical, EdgeInsets margins, std::shared_ptr<Scroller> scroller = nullptr, double underTop = 0.0)
        : horizontal_(horizontal), vertical_(vertical), margins_(margins), scroller_(std::move(scroller)), underTop_(underTop) {}
    Scroller* ScrolledBy() const override { return scroller_.get(); }
    bool Horizontal() const { return horizontal_; }
    bool Vertical() const { return vertical_; }
    EdgeInsets MarginsIn(const Rect& bounds, const LayoutContext& context) const;
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    Spacing GetSpacing(std::span<LayoutChild* const>, const LayoutContext&) const override { return Spacing::Leaf(); }
    double LayoutPriority(std::span<LayoutChild* const>) const override { return 0.0; }

private:
    bool horizontal_, vertical_;
    EdgeInsets margins_;
    std::shared_ptr<Scroller> scroller_;
    double underTop_;
};

// ignoresSafeArea(edges:): the child over the safe area's insets at the edges it meets, and up to the tree's top where it begins right under what lies over it.
class IgnoresSafeAreaLayout final : public LayoutSpec {
public:
    IgnoresSafeAreaLayout(EdgeSet edges, double underTop) : edges_(edges), underTop_(underTop) {}
    EdgeSet ReachesSafeArea() const override { return edges_; }
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;

private:
    EdgeSet edges_;
    double underTop_;
};

// Around a scroll view: one that meets what insets the safe area goes on under it (the Graph gives it that room), and one placed right under what
// lies over the tree's top edge reaches the edge itself.
class ReachSafeAreaLayout final : public LayoutSpec {
public:
    explicit ReachSafeAreaLayout(double underTop) : underTop_(underTop) {}
    EdgeSet ReachesSafeArea() const override { return EdgeSet::All; }
    bool TellsWhatItReached() const override { return true; }
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    Spacing GetSpacing(std::span<LayoutChild* const>, const LayoutContext&) const override { return Spacing::Leaf(); }
    double LayoutPriority(std::span<LayoutChild* const>) const override { return 0.0; }

private:
    double underTop_;
};

// A value with this trait, as a pop-up button and a menu's have it, lets the row's padding under it be 3 less.
struct ReducedFormRowBottomKey {
    using Value = bool;
    static constexpr double Reduction = 3.0;
};

// And one with this stands at the row's top whatever the lines of its text and the label's (a large switch).
struct TopAlignedFormValueKey {
    using Value = bool;
};

// GroupedFormRowLayout (Notes\Settings\SettingsWindow26B131.md, sections 11.2, 25 and 32): child 0 the label, the others the values. The label is at
// the rect's top-leading corner. Values that fit beside it go from the last to the first at (maxX - offset, minY + yOffset), top-trailing, the
// offset growing by the item's width and the gap (10); yOffset lines their first text baseline up with the label's when the label and
// every value state one, else their middles with the middle of the label's first line, 0 without either. Values that do not fit go under it.
// Open seams: GroupedRowForced (two environment values that force either arrangement: who sets them is not read), GroupedRowGrouping (the key that
// widens a gap to 16 has no caller), GroupedRowFill (preferredSize's width is the
// sum of the items; the row takes the width proposed when it is more, so it spans its column as the Spacer of the HStack did).
class GroupedFormRowLayout final : public LayoutSpec {
public:
    // The distance between the label and a value, and between values (`place`, 0x19b74bbd8).
    static constexpr double Gap = 10.0;
    // The most of the row the label keeps from the values.
    static constexpr double LabelShare = 0.45;
    // Between the label and the value under it, and between values under one another.
    static constexpr double UnderLabel = 8.0, UnderValue = 6.0;
    // A value lined up this far or more above the rect's top is put at the top instead (`updateAlignment`, 0x19b74e4a4).
    static constexpr double OffsetFloor = -5.0;

    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    Spacing GetSpacing(std::span<LayoutChild* const>, const LayoutContext&) const override { return Spacing::Leaf(); }
    double LayoutPriority(std::span<LayoutChild* const>) const override { return 0.0; }

private:
    struct Entry {
        Size size;
        double yOffset = 0.0;
        double reduced = 0.0;   // what it leaves out of the row's height at its bottom
    };
    // The items' sizes and the values' yOffsets (index 0 the label's, its yOffset 0).
    struct Arrangement {
        bool beside = true;
        std::vector<Entry> entries;
    };
    static bool Beside(std::optional<double> width, std::span<LayoutChild* const> children);
    static Arrangement Arrange(std::optional<double> width, std::span<LayoutChild* const> children);
    static void AlignValues(std::span<LayoutChild* const> children, std::vector<Entry>& entries);
};

// InsetViewLayout, behaviour 0 (safeAreaBar and safeAreaInset): child 0 the content, child 1 the bar at the edge. `gives`: the content is given the
// safe area, under which a scroll view goes.
class InsetViewLayout final : public LayoutSpec {
public:
    InsetViewLayout(Edge edge, AlignmentKey alignment, std::optional<double> spacing, bool gives) : edge_(edge), alignment_(alignment), spacing_(spacing), gives_(gives) {}
    std::optional<EdgeInsets> SafeAreaInset(const Rect&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    double SpacingBetween(std::span<LayoutChild* const> children, const LayoutContext& context) const;
    Size SizeThatFits(const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    std::vector<Placement> Place(const Rect&, const ProposedSize&, std::span<LayoutChild* const>, const LayoutContext&) const override;
    Spacing GetSpacing(std::span<LayoutChild* const> children, const LayoutContext& context) const override;
    double LayoutPriority(std::span<LayoutChild* const>) const override { return 0.0; }

private:
    ProposedSize BarProposal(const ProposedSize& parent, double spacing, LayoutChild& content) const;

    Axis Along() const { return edge_ == Edge::Top || edge_ == Edge::Bottom ? Axis::Vertical : Axis::Horizontal; }
    bool First() const { return edge_ == Edge::Top || edge_ == Edge::Leading; }

    Edge edge_;
    AlignmentKey alignment_;   // across the axis
    std::optional<double> spacing_;
    bool gives_;
};

} // namespace Glassier::Runtime
