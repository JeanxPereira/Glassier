#include "Node.h"

#include <cmath>
#include <limits>
#include <unordered_set>

// The lazy stacks and grids of a Graph (Notes\SwiftUI\LazyStack26B131.md, LazyGrid26B131.md). One placement serves the four: views follow one
// another along the axis in groups, a header, a footer or a row of as many cells as there are columns across it. A stack has one column.
namespace Glassier::Runtime {

using Detail::Node;

namespace {

constexpr double kEndless = std::numeric_limits<double>::infinity();

//@own: a size's side along an axis
double Along(Size size, Axis axis) { return axis == Axis::Vertical ? size.height : size.width; }
//@own: a rectangle's length along an axis
double Length(const Rect& r, Axis axis) { return axis == Axis::Vertical ? r.height : r.width; }
//@own: the other axis
Axis Across(Axis axis) { return axis == Axis::Vertical ? Axis::Horizontal : Axis::Vertical; }
//@own: a proposal by its sides across and along an axis
ProposedSize Proposal(Axis axis, std::optional<double> across, std::optional<double> along) {
    return axis == Axis::Vertical ? ProposedSize{across, along} : ProposedSize{along, across};
}
//@own: a size by its sides across and along an axis
Size SizeOf(Axis axis, double across, double along) { return axis == Axis::Vertical ? Size{across, along} : Size{along, across}; }
// From a stack's leading edge to that of what its scroll view shows.
//@own: from right to left both are right edges
double Shows(const Detail::ScrollContext& scroll, const Rect& stack, Axis axis, LayoutDirection direction) {
    const Point at = scroll.scroller->Position();
    if (axis == Axis::Vertical) return scroll.bounds.y + at.y - stack.y;
    if (direction == LayoutDirection::RightToLeft) return stack.x + stack.width - (scroll.bounds.x + scroll.bounds.width) + at.x;
    return scroll.bounds.x + at.x - stack.x;
}

// The group a view is in: the views of `count` from `begin`, side by side.
struct Group {
    std::size_t begin = 0, count = 1;
    Detail::LazyModel::Role role = Detail::LazyModel::Role::Row;
};

//@own: a header and a footer are alone; the last row of a section may be short
Group GroupOf(const Detail::LazyModel& model, std::size_t index, std::size_t columns) {
    const Detail::LazyModel::Item item = model.At(index);
    if (item.role != Detail::LazyModel::Role::Row) return {index, 1, item.role};
    const std::size_t before = item.row % columns;
    return {index - before, std::min(columns, model.sections[item.section].count - (item.row - before)), item.role};
}

// Where a planned grid has the group a view is in.
//@own: its section's header, footer, or a line of it
LazySpan Planned(const Detail::LazyModel& model, std::size_t index, double across, std::size_t columns) {
    const Detail::LazyModel::Item item = model.At(index);
    if (item.role == Detail::LazyModel::Role::Header) return model.plan->Header(across, item.section);
    if (item.role == Detail::LazyModel::Role::Footer) return model.plan->Footer(across, item.section);
    return model.plan->Line(across, item.section, item.row / columns);
}

//@own: the first group of a planned grid that ends after a place, the last one where none does
Detail::LazyCursor PlannedStart(const Detail::LazyModel& model, double from, double across, std::size_t columns) {
    std::size_t low = 0, high = model.count;
    while (low < high) {
        const Group group = GroupOf(model, low + (high - low) / 2, columns);
        const LazySpan span = Planned(model, group.begin, across, columns);
        if (span.start + span.length <= from) low = group.begin + group.count;
        else high = std::max(group.begin, low);
    }
    return {GroupOf(model, std::min(low, model.count - 1), columns).begin, from};
}

// Each view's place from the start of the stack, and the proposal it is placed with.
struct PlacedView {
    std::size_t index;
    double across, along;
    Size size;
    ProposedSize proposal;
};

} // namespace

//@own: see Graph::Impl::LazySize
Size Detail::Node::LazySize(const ProposedSize& proposal) { return graph->LazySize(*this, proposal); }

//@re D SwiftUICore LazyVStackLayout.minorGeometry
std::vector<GridColumn> Detail::LazyModel::Columns(double across) const {
    if (plan) return plan->Columns(across);
    if (items.empty()) return {{0.0, across, alignment, 0.5}};
    return GridColumns(items, alignment, across, Across(axis));
}

//@own: the ids of every view of the sections that give them, for what a change of the data adds and takes away; none when a section does not
std::optional<std::unordered_set<std::string>> Detail::LazyModel::Ids() const {
    std::unordered_set<std::string> ids;
    for (const LazySection& s : sections) {
        if (s.count > 0 && !s.id) return std::nullopt;
        for (std::size_t i = 0; i < s.count; ++i) ids.insert(s.id(i));
    }
    return ids;
}

//@own: a new description of the views; one made with an animation keeps which of them come and go
void Graph::Impl::DescribeLazy(Node& node, const std::shared_ptr<const Detail::ElementModel>& model) {
    if (!node.lazy) node.lazy = std::make_unique<Detail::LazyState>();
    Detail::LazyState& state = *node.lazy;
    state.added.clear(), state.removed.clear();
    state.animation = transaction.animation;
    if (node.model && transaction.animation.Animates()) {
        const auto before = static_cast<const Detail::LazyModel&>(*node.model).Ids(), after = static_cast<const Detail::LazyModel&>(*model).Ids();
        if (before && after) {
            for (const std::string& id : *after)
                if (!before->contains(id)) state.added.insert(id);
            for (const std::string& id : *before)
                if (!after->contains(id)) state.removed.insert(id);
        }
    }
    node.model = model;
    ++state.description;
}

//@own: the node of the view at an index, made or brought to the present description when it is first asked for
Node& Graph::Impl::LazyItem(Node& node, std::size_t index) {
    const auto& model = static_cast<const Detail::LazyModel&>(*node.model);
    Detail::LazyState& state = *node.lazy;
    for (auto& child : node.children)
        if (child->position == index && child->description == state.description) return *child;
    const Detail::LazyModel::Item item = model.At(index);
    const Element element = [&] {
        const Detail::EnvironmentScope scope(node.environment);
        return model.Describe(item);
    }();
    auto match = std::find_if(node.children.begin(), node.children.end(), [&](const std::unique_ptr<Node>& child) {
        if (child->model->Type() != element.Model()->Type() || child->description == state.description) return false;
        return element.ExplicitId() ? child->explicitId == element.ExplicitId() : !child->explicitId && child->position == index;
    });
    std::unique_ptr<Node> made;
    const Transaction outer = transaction;
    // A row that comes to show is not an insertion; one the data gained is, in the layout's animation, and so is what comes in a row that was there.
    const Animation animation = state.animation.value_or(layoutAnimation);
    const bool inserted = element.ExplicitId() && animation.Animates() && state.added.contains(*element.ExplicitId());
    const int around = making;
    making = inserted || match != node.children.end() ? 0 : making + 1;
    transaction.animation = animation;
    if (match != node.children.end()) {
        made = std::move(*match);
        node.children.erase(match);
        made->position = index;
        Apply(*made, element, node.environment, false);
    } else {
        made = Make(element, index, node.environment);
    }
    making = around, transaction = outer;
    made->layer = static_cast<int>(item.role), made->description = state.description;
    RefreshStacks(*made, std::nullopt, node.context.container);
    const auto after = std::find_if(node.children.begin(), node.children.end(), [&](const std::unique_ptr<Node>& child) { return child->position > index; });
    return **node.children.insert(after, std::move(made));
}

// The rows that no longer show go at once (seam LazyRowRelease); one the data lost goes with its transition.
//@re D SwiftUICore sub_1910A09AC
void Graph::Impl::ReleaseRows(Node& node, const std::set<std::size_t>& kept) {
    std::vector<std::unique_ptr<Node>> children = std::move(node.children);
    node.children.clear();
    for (std::unique_ptr<Node>& child : children) {
        if (child->description == node.lazy->description && kept.contains(child->position)) {
            node.children.push_back(std::move(child));
        } else if (layoutAnimation.Animates() && child->description != node.lazy->description && child->explicitId && node.lazy->removed.contains(*child->explicitId)) {
            const Transaction outer = transaction;
            transaction.animation = layoutAnimation;
            Remove(node, std::move(child));
            transaction = outer;
        } else {
            Drop(*child);
        }
    }
}

// The most that any view of the group asks of the one before it in its column.
//@re D SwiftUICore sub_190A834C4
double Graph::Impl::LazySpacing(Node& node, std::size_t index, std::size_t columns) {
    if (index == 0) return 0.0;
    const auto& model = static_cast<const Detail::LazyModel&>(*node.model);
    if (model.spacing) return *model.spacing;
    const Group before = GroupOf(model, index - 1, columns), own = GroupOf(model, index, columns);
    double spacing = 0.0;
    for (std::size_t j = 0; j < own.count; ++j) {
        const bool row = before.role == Detail::LazyModel::Role::Row;
        if (row && j >= before.count) continue;   // nothing above it
        const Spacing above = LazyItem(node, before.begin + (row ? j : 0)).GetSpacing(), next = LazyItem(node, own.begin + j).GetSpacing();
        spacing = std::max(spacing, above.DistanceToSuccessorView(model.axis, node.context.direction, next).value_or(DefaultSpacing(model.axis)));
    }
    return spacing;
}

// The group that begins at an index measured at the cursor, which goes past it; its length, its longest view's. Headers and footers are no
// part of the mean.
//@re D SwiftUICore sub_1905EEAC0
double Graph::Impl::LazyMeasure(Node& node, std::size_t index, Detail::LazyCursor& at, double across, std::span<const GridColumn> columns) {
    const auto& model = static_cast<const Detail::LazyModel&>(*node.model);
    const Group group = GroupOf(model, index, columns.size());
    if (model.plan) {
        const LazySpan span = Planned(model, group.begin, across, columns.size());
        at = {group.begin + group.count, span.start + span.length};
        return span.length;
    }
    const bool row = group.role == Detail::LazyModel::Role::Row;
    const double spacing = LazySpacing(node, group.begin, columns.size());
    double length = 0.0;
    for (std::size_t j = 0; j < group.count; ++j)
        length = std::max(length, Along(LazyItem(node, group.begin + j).SizeThatFits(Proposal(model.axis, row ? columns[j].width : across, std::nullopt)), model.axis));
    if (row) node.lazy->estimates.Add(group.begin, length, group.begin > 0 ? std::optional(spacing) : std::nullopt);
    at.position += spacing + length, at.index = group.begin + group.count;
    return length;
}

// Without a side across, a stack takes its first view's and a grid its first row's (HVGrid.flexibleMinorSize, 0x19b8ed2d8). The answer across is
// never less than what the columns take.
//@re D SwiftUICore LazyStack.measureEstimates
Size Graph::Impl::LazySize(Node& node, const ProposedSize& proposal) {
    const auto& model = static_cast<const Detail::LazyModel&>(*node.model);
    Detail::LazyState& state = *node.lazy;
    const Axis minor = Across(model.axis);
    const std::optional<double> offered = proposal[minor];
    if (model.count == 0) return SizeOf(model.axis, offered.value_or(0.0), 0.0);
    double across = offered.value_or(0.0);
    if (model.plan && offered) return SizeOf(model.axis, across, model.plan->Length(across));
    if (!offered && model.items.empty()) {
        across = Along(LazyItem(node, 0).SizeThatFits({}), minor);
    } else if (!offered) {
        const std::size_t first = model.At(0).role == Detail::LazyModel::Role::Header ? 1 : 0;
        for (std::size_t i = 0; i < model.items.size(); ++i) {
            if (first + i < model.count) across += Along(LazyItem(node, first + i).SizeThatFits({}), minor);
            if (i + 1 < model.items.size()) across += model.items[i].spacing.value_or(DefaultSpacing(minor));
        }
    }
    const std::vector<GridColumn> columns = model.Columns(across);
    if (columns.empty()) return SizeOf(model.axis, across, 0.0);
    for (const GridColumn& c : columns) across = std::max(across, c.origin + c.width);
    Detail::LazyCursor at;
    if (state.placed && state.placed->first.index < model.count && state.across == across) {
        at = state.placed->first, at.index = GroupOf(model, at.index, columns.size()).begin;
        for (const std::size_t end = std::min(state.placed->end.index, model.count); at.index < end;) LazyMeasure(node, at.index, at, across, columns);
    } else if (state.estimates.Empty()) {
        for (const std::size_t end = std::min(2 * columns.size(), model.count); at.index < end;) LazyMeasure(node, at.index, at, across, columns);
    }
    const double rows = std::ceil(static_cast<double>(model.count - at.index) / static_cast<double>(columns.size()));
    double length = at.position + state.estimates.RowSize() * rows;
    if (at.index == 0 && rows != 0.0) length -= state.estimates.Spacing();
    return SizeOf(model.axis, std::max(across, 0.0), std::ceil(length));
}

// Only the views that meet what the scroll view shows are placed, from a row found by what was placed last or by the mean; a pinned header is
// kept at the start of what shows, and gives way to the end of its section.
//@re D SwiftUICore LazyStack.place
void Graph::Impl::PlaceLazy(Node& node, const Rect& bounds) {
    using Role = Detail::LazyModel::Role;
    const auto& model = static_cast<const Detail::LazyModel&>(*node.model);
    Detail::LazyState& state = *node.lazy;
    state.scroll = scroll, state.safe = safe;
    const Axis axis = model.axis;
    const bool scrolls = scroll.scroller != nullptr && scroll.Along(axis);
    const double extent = Length(bounds, axis), across = Length(bounds, Across(axis));
    const double viewport = scrolls ? Length(scroll.bounds, axis) : 0.0;
    const double shows = scrolls ? Shows(scroll, bounds, axis, node.context.direction) : 0.0;
    const double from = std::max(shows, 0.0), to = scrolls ? shows + viewport : kEndless;
    const std::vector<Detail::LazyState::Held> held = std::move(state.held);
    state.held.clear();
    const bool sized = std::abs(state.viewport - viewport) >= 0.01, longer = std::abs(state.length - extent) >= 0.1;
    state.from = from, state.to = to, state.length = extent, state.viewport = viewport;
    if (model.rows) model.rows->placed.clear();
    const std::vector<GridColumn> columns = model.Columns(across);
    if (model.count == 0 || across <= 0.0 || to <= from || columns.empty()) {
        state.placed.reset(), state.top = state.bottom = 0.0;
        ReleaseRows(node, {});
        return;
    }
    const std::size_t per = columns.size();
    if (state.across != across || (state.placed && state.placed->first.index >= model.count)) state.placed.reset();
    state.across = across;
    if (state.placed) state.placed->first.index = GroupOf(model, state.placed->first.index, per).begin;

    std::optional<Detail::LazyCursor> start = model.plan ? std::optional(PlannedStart(model, from, across, per)) : Detail::LazyStart(state.estimates, state.placed, from, viewport, model.count, extent, per);
    if (!start) {
        // A little before the rows placed last: those between are measured backwards.
        Detail::LazyCursor back = state.placed->first;
        for (std::size_t left = Detail::LazyBackwards(state.estimates, *state.placed, viewport, per); left > 0 && back.index > 0 && back.position > from + 0.01; --left) {
            const std::size_t begin = GroupOf(model, back.index - 1, per).begin;
            Detail::LazyCursor measured;
            LazyMeasure(node, begin, measured, across, columns);
            back = {begin, back.position - measured.position};
        }
        if (back.index == 0) start = Detail::LazyCursor{};
        else start = back.position <= from + 0.01 ? back : Detail::LazyStartFromLength(state.estimates, from, model.count, extent, per);
    }
    start->index = GroupOf(model, start->index, per).begin;

    std::vector<PlacedView> placed;
    std::optional<Detail::LazyRange> range;
    // A view at its anchor's place in its column and in its group's length. One column proposes no length of the row.
    const auto place = [&](std::size_t index, std::size_t column, bool cell, double top, double length) {
        const GridColumn c = cell ? columns[column] : GridColumn{0.0, across, model.alignment, 0.5};
        const ProposedSize asked = Proposal(axis, c.width, model.items.empty() || (cell && per == 1) ? std::nullopt : std::optional<double>(length));
        const Size size = LazyItem(node, index).SizeThatFits(asked);
        placed.push_back({index, c.origin + c.anchorAcross * (c.width - Along(size, Across(axis))), top + c.anchorAlong * (length - Along(size, axis)), size, asked});
    };
    Detail::LazyCursor at = *start;
    while (at.index < model.count) {
        const Detail::LazyCursor before = at;
        const Group group = GroupOf(model, before.index, per);
        const double length = LazyMeasure(node, before.index, at, across, columns), top = at.position - length;
        const bool seen = length > 0.0 ? std::max(from, top) < std::min(at.position, to) : top >= from && top < to;
        if (seen) {
            if (!range) range = Detail::LazyRange{before, at};
            range->end = at;
            for (std::size_t j = 0; j < group.count; ++j) place(group.begin + j, j, group.role == Role::Row, top, length);
        }
        if (at.position >= to) break;
    }
    state.placed = range ? range : std::optional(Detail::LazyRange{*start, *start});
    state.top = placed.empty() ? from : placed.front().along, state.bottom = at.index >= model.count ? kEndless : at.position;
    for (const PlacedView& p : placed) state.top = std::min(state.top, p.along);
    if (state.placed->first.index == 0) state.top = 0.0;

    // pinSectionHeadersAndFooters, a section at a time over the views placed.
    if (scrolls && !placed.empty() && (model.pinned.sectionHeaders || model.pinned.sectionFooters)) {
        // What shows, less what stands over the content's margins.
        const EdgeInsets& m = scroll.margins;
        const double pinStart = shows + (axis == Axis::Vertical ? m.top : m.leading), pinEnd = shows + viewport - (axis == Axis::Vertical ? m.bottom : m.trailing);
        std::size_t begin = 0;
        for (std::size_t s = 0; s < model.sections.size(); begin += Detail::LazyModel::Items(model.sections[s++])) {
            const std::size_t end = begin + Detail::LazyModel::Items(model.sections[s]);
            double low = kEndless, high = -kEndless;
            for (const PlacedView& p : placed) {
                if (p.index < begin || p.index >= end) continue;
                const Role role = model.At(p.index).role;
                if (role != Role::Header) low = std::min(low, p.along);
                if (role != Role::Footer) high = std::max(high, p.along + Along(p.size, axis));
            }
            const auto placedAt = [&](std::size_t index) -> PlacedView& {
                auto it = std::find_if(placed.begin(), placed.end(), [&](const PlacedView& p) { return p.index == index; });
                if (it != placed.end()) return *it;
                place(index, 0, false, 0.0, Along(LazyItem(node, index).SizeThatFits(Proposal(axis, across, std::nullopt)), axis));
                return placed.back();
            };
            // The header of a section that shows is there even when its own place is far above, and so is its footer.
            if (model.pinned.sectionHeaders && model.sections[s].header && high > low) {
                const bool there = std::any_of(placed.begin(), placed.end(), [&](const PlacedView& p) { return p.index == begin; });
                PlacedView& header = placedAt(begin);
                const double length = Along(header.size, axis);
                header.along = std::min(std::max(there ? header.along : -length, pinStart), high - length);
            }
            if (model.pinned.sectionFooters && model.sections[s].footer && low < kEndless) {
                const bool there = std::any_of(placed.begin(), placed.end(), [&](const PlacedView& p) { return p.index == end - 1; });
                PlacedView& footer = placedAt(end - 1);
                footer.along = std::min(std::max(there ? footer.along : kEndless, low), std::max(pinEnd - Along(footer.size, axis), low));
            }
        }
    }

    std::set<std::size_t> kept;
    for (const PlacedView& p : placed) kept.insert(p.index);
    ReleaseRows(node, kept);
    for (const PlacedView& p : placed) {
        Node& item = LazyItem(node, p.index);
        const Point origin = axis == Axis::Vertical ? Point{p.across, p.along} : Point{p.along, p.across};
        Place(item, Mirrored({bounds.x + origin.x, bounds.y + origin.y, p.size.width, p.size.height}, bounds, node.context.direction), p.proposal);
        if (item.layer == 0) state.held.push_back({item.explicitId, p.index, p.along});
        if (const Detail::LazyModel::Item at = model.At(p.index); model.rows && at.role == Role::Row) model.rows->placed.push_back({at.section, at.row, p.along, Along(p.size, axis)});
    }
    state.animation.reset();

    // makeAnchorTranslationIfNeeded: with another length before it, the row that shows first stays where it was; not at the content's ends.
    if (scrolls && (sized || longer) && from > 0.0 && to < extent && !held.empty()) {
        const auto nearest = std::min_element(held.begin(), held.end(), [&](const auto& a, const auto& b) { return std::abs(a.along - from) < std::abs(b.along - from); });
        const auto same = std::find_if(state.held.begin(), state.held.end(), [&](const auto& row) { return nearest->id ? row.id == nearest->id : !row.id && row.index == nearest->index; });
        if (same != state.held.end() && std::abs(same->along - nearest->along) >= 0.01) {
            const double by = same->along - nearest->along;
            scroll.scroller->Adjust(axis == Axis::Vertical ? Point{0.0, by} : Point{by, 0.0}), unsettled = true;
        }
    }
    const double rest = std::ceil(static_cast<double>(model.count - state.placed->end.index) / static_cast<double>(per));
    const double length = model.plan ? model.plan->Length(across) : std::ceil(at.index >= model.count ? at.position : state.placed->end.position + state.estimates.RowSize() * rest);
    unsettled = unsettled || length != extent;
}

// A row that is placed has its measured place; any other one its place by the mean, from the rows placed last when it is not before the start.
//@re D SwiftUICore LazyStack.boundingRect(at:)
Rect Graph::Impl::LazyBounds(const Node& node, std::size_t index) const {
    for (const auto& child : node.children)
        if (child->position == index && child->description == node.lazy->description) return child->target;
    const auto& model = static_cast<const Detail::LazyModel&>(*node.model);
    const Detail::LazyState& state = *node.lazy;
    const std::size_t per = std::max(model.Columns(state.across).size(), std::size_t{1});
    if (model.plan) {
        const LazySpan span = Planned(model, index, state.across, per);
        return {node.target.x, node.target.y + span.start, node.target.width, span.length};
    }
    const auto rows = [&](std::size_t to) { return static_cast<double>(to / per); };
    double at = state.estimates.RowSize() * rows(index);
    if (state.placed)
        if (const double near = state.placed->first.position + state.estimates.RowSize() * (rows(index) - rows(state.placed->first.index)); near >= 0.0) at = near;
    const Rect& b = node.target;
    const double length = state.estimates.Length();
    return model.axis == Axis::Vertical ? Rect{b.x, b.y + at, b.width, length} : Mirrored({b.x + at, b.y, length, b.height}, b, node.context.direction);
}

//@own: whether what shows of a lazy stack is no longer what was placed: always for one with pinned views
bool Graph::Impl::LazyMoved(const Node& node) const {
    const Detail::LazyState& state = *node.lazy;
    const auto& model = static_cast<const Detail::LazyModel&>(*node.model);
    if (state.scroll.scroller == nullptr || !state.scroll.Along(model.axis)) return false;
    const double shows = Shows(state.scroll, node.target, model.axis, node.context.direction);
    const double from = std::max(shows, 0.0), to = shows + Length(state.scroll.bounds, model.axis);
    return (from != state.from || to != state.to) && (model.pinned.sectionHeaders || model.pinned.sectionFooters || from < state.top || to > state.bottom);
}

} // namespace Glassier::Runtime
