// Addresses are SwiftUI's.
#include <Glassier/Components/HSplitView.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/SplitView.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

// The least a divider is grabbed over (0x18a54b538, AppKit's).
constexpr double kThin = SplitThinDividerWidth, kGrab = 5.0;

// What a split view keeps: its lengths, and where its dividers were last put.
struct SplitKept {
    SplitViewModel model{{}};
    std::vector<double> dividers;   // each one's start along the axis
};

// The children, a line between each two, and over each line what is grabbed.
class SplitLayout final : public Runtime::LayoutSpec {
public:
    //@own: along an axis, with what is kept
    SplitLayout(Runtime::Axis axis, std::size_t count, std::shared_ptr<SplitKept> kept) : axis_(axis), count_(count), kept_(std::move(kept)) {}

    //@own: what it is offered, else its views' ideal lengths and the largest across
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        Size size;
        for (std::size_t i = 0; i < count_; ++i) {
            const Size fits = children[i]->SizeThatFits(Along(std::nullopt, axis_ == Runtime::Axis::Horizontal ? proposal.height : proposal.width));
            if (axis_ == Runtime::Axis::Horizontal) size = {size.width + fits.width + (i ? kThin : 0.0), std::max(size.height, fits.height)};
            else size = {std::max(size.width, fits.width), size.height + fits.height + (i ? kThin : 0.0)};
        }
        return {proposal.width.value_or(size.width), proposal.height.value_or(size.height)};
    }

    //@own: the model's lengths and lines
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        const bool horizontal = axis_ == Runtime::Axis::Horizontal;
        const double across = horizontal ? bounds.height : bounds.width;
        kept_->model.SetColumns(Columns(children, across));
        kept_->model.SetWidth(horizontal ? bounds.width : bounds.height);
        kept_->dividers.clear();
        const auto at = [&](double from, double length) {
            return Runtime::Placement{horizontal ? Rect{bounds.x + from, bounds.y, length, across} : Rect{bounds.x, bounds.y + from, across, length}, Along(length, across)};
        };
        std::vector<Runtime::Placement> placed;
        for (std::size_t i = 0; i < count_; ++i) {
            const Rect frame = kept_->model.Frame(i, 0.0);
            placed.push_back(at(frame.x, frame.width));
            if (i + 1 < count_) kept_->dividers.push_back(frame.x + frame.width);
        }
        for (const double x : kept_->dividers) placed.push_back(at(x, kThin));
        for (const double x : kept_->dividers) placed.push_back(at(x + (kThin - kGrab) * 0.5, kGrab));
        return placed;
    }

private:
    //@own: a spacer's has no end, and holds as a view without one
    static double Priority(Runtime::LayoutChild& child) {
        const double priority = child.LayoutPriority();
        return std::isfinite(priority) ? priority : 0.0;
    }

    //@own: a proposal by its length along the axis
    Runtime::ProposedSize Along(std::optional<double> along, std::optional<double> across) const {
        return axis_ == Runtime::Axis::Horizontal ? Runtime::ProposedSize{along, across} : Runtime::ProposedSize{across, along};
    }

    // Each view's least and greatest length are what it takes when offered none and all; the one of the highest layoutPriority holds the least.
    //@re D SwiftUI sub_19B0DA674
    std::vector<SplitColumn> Columns(std::span<Runtime::LayoutChild* const> children, double across) const {
        constexpr double kHolds = 250.0, kRange = 199.0;
        std::vector<SplitColumn> columns(count_);
        double least = std::numeric_limits<double>::infinity(), most = -least;
        for (std::size_t i = 0; i < count_; ++i) least = std::min(least, Priority(*children[i])), most = std::max(most, Priority(*children[i]));
        for (std::size_t i = 0; i < count_; ++i) {
            const auto length = [&](std::optional<double> offered) {
                const Size fits = children[i]->SizeThatFits(Along(offered, across));
                return axis_ == Runtime::Axis::Horizontal ? fits.width : fits.height;
            };
            columns[i].minimum = length(0.0), columns[i].ideal = length(std::nullopt);
            if (const double greatest = length(std::numeric_limits<double>::infinity()); greatest < std::numeric_limits<double>::infinity()) columns[i].maximum = greatest;
            columns[i].holdingPriority = most > least ? kHolds - kRange * (Priority(*children[i]) - least) / (most - least) : kHolds;
        }
        return columns;
    }

    Runtime::Axis axis_;
    std::size_t count_;
    std::shared_ptr<SplitKept> kept_;
};

// The divider under the pointer.
class DividerInput final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    //@own: the divider `index` of what is kept; `moved` is written when it goes
    DividerInput(Runtime::Axis axis, std::size_t index, std::shared_ptr<SplitKept> kept, Runtime::State<int> moved)
        : axis_(axis), index_(index), kept_(std::move(kept)), moved_(std::move(moved)) {}

    //@own: the press to the model, in its lengths
    void OnPointer(Runtime::PointerPhase phase, Point point, Size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        if (index_ >= kept_->dividers.size()) return;
        const double in = axis_ == Runtime::Axis::Horizontal ? point.x : point.y;
        const double at = kept_->dividers[index_] + (kThin - kGrab) * 0.5 + in;
        if (phase == Phase::Down) kept_->model.BeginDrag(index_, at);
        else if (phase == Phase::Drag) kept_->model.DragTo(at), moved_.Update([](int& n) { ++n; });
        else if (phase == Phase::Up || phase == Phase::Cancel) kept_->model.EndDrag();
    }

    //@re D AppKit sub_18A54B9EC
    std::optional<Runtime::ResizeCursor> Resizes(Point, Size) const override {
        using Cursor = Runtime::ResizeCursor;
        if (index_ >= kept_->dividers.size()) return std::nullopt;
        const bool horizontal = axis_ == Runtime::Axis::Horizontal;
        switch (kept_->model.CursorOf(index_)) {
        case SplitCursor::OnlyLeft: return horizontal ? Cursor::OnlyLeft : Cursor::OnlyUp;
        case SplitCursor::OnlyRight: return horizontal ? Cursor::OnlyRight : Cursor::OnlyDown;
        case SplitCursor::Both: break;
        }
        return horizontal ? Cursor::Both : Cursor::UpDown;
    }

private:
    Runtime::Axis axis_;
    std::size_t index_;
    std::shared_ptr<SplitKept> kept_;
    Runtime::State<int> moved_;
};

struct SplitPanes {
    Runtime::Axis axis;
    std::vector<Runtime::Element> children;
    Runtime::State<std::shared_ptr<SplitKept>> kept = std::make_shared<SplitKept>();
    Runtime::State<int> moved = 0;

    //@re D SwiftUI _SplitViewContainer.body.getter
    Runtime::Element body() const {
        using namespace Runtime;
        const std::size_t count = children.size();
        if (count == 0) return Spacer(0.0);
        std::vector<Element> parts;
        for (const Element& child : children) parts.push_back(child);
        for (std::size_t i = 0; i + 1 < count; ++i) parts.push_back(Shape(ShapeKind::Rectangle, SplitGlassDividerColor(Env<AppearanceKey>())));
        for (std::size_t i = 0; i + 1 < count; ++i) parts.push_back(Area(std::make_shared<DividerInput>(axis, i, *kept, moved)));
        return CustomLayout(std::make_shared<SplitLayout>(axis, count, *kept), std::move(parts));
    }
};

} // namespace

//@own: a split view across
Runtime::Element HSplitView(std::vector<Runtime::Element> children) { return SplitPanes{Runtime::Axis::Horizontal, std::move(children)}; }
//@own: a split view down
Runtime::Element VSplitView(std::vector<Runtime::Element> children) { return SplitPanes{Runtime::Axis::Vertical, std::move(children)}; }

} // namespace Glassier::Components
