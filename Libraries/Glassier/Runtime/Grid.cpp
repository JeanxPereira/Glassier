#include <Glassier/Runtime/Layout.h>
#include <Glassier/Runtime/View.h>

#include "Grid.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <tuple>
#include <utility>

namespace Glassier::Runtime {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr std::size_t kAcross = 0, kDown = 1;   // the columns, the rows

// What a cell carries for its Grid.
struct RowKey {
    struct Value {
        std::size_t row = 0;
        std::optional<VerticalAlignment> alignment;
    };
};
struct ColumnsKey {
    using Value = int;
};
struct AnchorKey {
    using Value = UnitPoint;
};
struct ColumnAlignmentKey {
    using Value = HorizontalAlignment;
};
struct UnsizedKey {
    using Value = std::array<bool, 2>;
};

// What a GridRow is until a container takes its cells.
struct CellsKey {
    struct Value {
        GridRowOptions options;
        std::vector<Element> cells;
        const Detail::ElementModel* row = nullptr;
    };
};

//@own: a row's cells, each with what was given to the row, and known by the row's id where it has one
std::vector<Element> CellsOf(const Element& row, const CellsKey::Value& of) {
    if (row.Model().get() != of.row) throw std::logic_error("a modifier around a GridRow: put it on the row's cells");
    std::vector<Element> out;
    for (std::size_t i = 0; i < of.cells.size(); ++i) {
        Element cell = of.cells[i];
        for (const auto& [key, value] : *row.Traits())
            if (key != typeid(CellsKey)) cell = std::move(cell).TraitFrom(key, value);
        if (row.ExplicitId() && !cell.ExplicitId()) cell = std::move(cell).Id(*row.ExplicitId() + "." + std::to_string(i));
        out.push_back(std::move(cell));
    }
    return out;
}

//@own: a side of a size
double Along(Size size, std::size_t axis) { return axis == kAcross ? size.width : size.height; }

struct Track {
    double spacing = 0.0;   // before it
    std::optional<AlignmentKey> key;
    double at = 0.0, length = 0.0, available = 0.0;
    int slots = 0, pending = 0;
};

struct Cell {
    LayoutChild* child = nullptr;
    std::array<std::size_t, 2> from{}, to{};
    std::array<std::optional<double>, 2> anchor;   // none: by the alignment
    std::array<bool, 2> unsized{};
    std::optional<ProposedSize> proposal;
    Size size{};
    std::array<double, 2> offset{};
    //@own: how many tracks it is over
    std::size_t Span(std::size_t axis) const { return to[axis] - from[axis]; }
};

// A length that a cell over several tracks needs and they do not have yet.
struct Earmark {
    std::size_t from, to;
    double length;
};

// GridLayout.Cache: the cells in their tracks, and the tracks for one proposal (Notes\SwiftUICore\Grid26B131.md). A cell over several columns
// widens none of them until the end. What the binary keeps back for the cells of a lower priority never comes to anything there, and is left out.
class Solver {
public:
    //@re D SwiftUI GridLayout.makeCache(subviews:)
    Solver(const GridOptions& options, std::span<LayoutChild* const> children, LayoutDirection direction) : options_(options), direction_(direction) {
        TakeCells(children);
        Space(kAcross, options.horizontalSpacing), Space(kDown, options.verticalSpacing);
    }

    //@re D SwiftUI GridLayout.Cache.setProposal(_:)
    void Propose(const ProposedSize& proposal) {
        proposal_ = proposal;
        if (!proposal.width && !proposal.height)
            for (Cell& cell : cells_) Resize(cell, proposal);
        else SizeGenerally();
        Finish();
        Align(kAcross, AlignmentKey::Horizontal(options_.alignment.horizontal)), Align(kDown, AlignmentKey::Vertical(options_.alignment.vertical));
        for (std::vector<Track>& tracks : tracks_)
            for (std::size_t i = 1; i < tracks.size(); ++i) tracks[i].at = tracks[i - 1].at + tracks[i - 1].length + tracks[i].spacing;
    }

    //@re D SwiftUI GridLayout.Cache.size()
    Size Whole() const {
        const auto length = [](const std::vector<Track>& tracks) {
            double sum = 0.0;
            for (const Track& t : tracks) sum += t.spacing + t.length;
            return sum;
        };
        return {length(tracks_[kAcross]), length(tracks_[kDown])};
    }

    //@own: a cell's frame from the grid's corner
    Rect Frame(const Cell& cell) const {
        return {tracks_[kAcross][cell.from[kAcross]].at + cell.offset[kAcross], tracks_[kDown][cell.from[kDown]].at + cell.offset[kDown], cell.size.width, cell.size.height};
    }

    const std::vector<Cell>& Cells() const { return cells_; }

    // The edges of the cells that are at the grid's.
    //@re D SwiftUI GridLayout.spacing(subviews:cache:)
    Spacing Edges() const {
        if (cells_.empty()) return Spacing::Zero();
        Spacing out = Spacing::Empty();
        for (const Cell& cell : cells_) {
            std::uint8_t edges = 0;
            if (cell.from[kDown] == 0) edges |= EdgeSet::Top;
            if (cell.to[kDown] == tracks_[kDown].size()) edges |= EdgeSet::Bottom;
            if (cell.from[kAcross] == 0) edges |= EdgeSet::Leading;
            if (cell.to[kAcross] == tracks_[kAcross].size()) edges |= EdgeSet::Trailing;
            out.Incorporate(ToAbsolute(edges, LayoutDirection::LeftToRight), cell.child->GetSpacing());
        }
        return out;
    }

private:
    //@re D SwiftUI GridLayout.Cache.assignSubviews(_:)
    void TakeCells(std::span<LayoutChild* const> children) {
        std::size_t row = 0, column = 0;
        std::optional<std::size_t> current;   // the row the cursor is in
        std::vector<std::size_t> whole;       // the cells that are a row of their own
        std::vector<std::pair<std::size_t, HorizontalAlignment>> columnKeys;
        std::vector<std::pair<std::size_t, VerticalAlignment>> rowKeys;
        for (LayoutChild* child : children) {
            const RowKey::Value* in = child->Trait<RowKey>();
            if (!cells_.empty() && (!in || !current || *current != in->row)) ++row, column = 0;
            current = in ? std::optional(in->row) : std::nullopt;
            Cell cell;
            cell.child = child;
            const int* columns = child->Trait<ColumnsKey>();
            cell.from = {column, row}, cell.to = {column + static_cast<std::size_t>(std::max(columns ? *columns : 1, 1)), row + 1};
            if (const UnitPoint* anchor = child->Trait<AnchorKey>()) cell.anchor = {anchor->x, anchor->y};
            if (const std::array<bool, 2>* unsized = child->Trait<UnsizedKey>()) cell.unsized = *unsized;
            if (const HorizontalAlignment* key = child->Trait<ColumnAlignmentKey>()) columnKeys.emplace_back(column, *key);
            if (in && in->alignment) rowKeys.emplace_back(row, *in->alignment);
            if (!in) whole.push_back(cells_.size());
            column = cell.to[kAcross];
            cells_.push_back(std::move(cell));
        }
        std::size_t columns = 0;
        for (const Cell& cell : cells_) columns = std::max(columns, cell.to[kAcross]);
        tracks_[kAcross].resize(columns), tracks_[kDown].resize(cells_.empty() ? 0 : row + 1);
        const double fraction = AlignmentFraction(options_.alignment.horizontal);
        for (const std::size_t i : whole) {
            cells_[i].to[kAcross] = columns;
            if (!cells_[i].anchor[kAcross]) cells_[i].anchor[kAcross] = fraction;
        }
        for (Cell& cell : cells_)
            if (cell.Span(kAcross) > 1 && !cell.anchor[kAcross]) cell.anchor[kAcross] = fraction;
        // Of two alignments for one track the first stays.
        for (const auto& [at, key] : columnKeys)
            if (std::optional<AlignmentKey>& of = tracks_[kAcross][at].key; !of) of = AlignmentKey::Horizontal(key);
        for (const auto& [at, key] : rowKeys)
            if (std::optional<AlignmentKey>& of = tracks_[kDown][at].key; !of) of = AlignmentKey::Vertical(key);
        table_.assign(tracks_[kAcross].size() * tracks_[kDown].size(), nullptr);
        for (const Cell& cell : cells_)
            for (std::size_t r = cell.from[kDown]; r < cell.to[kDown]; ++r)
                for (std::size_t c = cell.from[kAcross]; c < cell.to[kAcross]; ++c) table_[r * columns + c] = &cell;
    }

    //@own: the cell over a place, null for an empty one
    const Cell* At(std::size_t column, std::size_t row) const { return table_[row * tracks_[kAcross].size() + column]; }

    // Before every track but the first; what the cells on its two sides ask for, the most of any line across, where it is not told.
    //@re D SwiftUI GridLayout.Cache.assignSpacing(in:)
    void Space(std::size_t axis, std::optional<double> told) {
        std::vector<Track>& tracks = tracks_[axis];
        const std::size_t lines = tracks_[1 - axis].size();
        const Axis along = axis == kAcross ? Axis::Horizontal : Axis::Vertical;
        for (std::size_t i = 1; i < tracks.size(); ++i) {
            if (told) {
                tracks[i].spacing = *told;
                continue;
            }
            for (std::size_t line = 0; line < lines; ++line) {
                const Cell* before = axis == kAcross ? At(i - 1, line) : At(line, i - 1);
                const Cell* after = axis == kAcross ? At(i, line) : At(line, i);
                if (!before || !after || before == after) continue;
                const double apart = before->child->GetSpacing().DistanceToSuccessorView(along, direction_, after->child->GetSpacing()).value_or(DefaultSpacing(along));
                tracks[i].spacing = std::max(tracks[i].spacing, apart);
            }
        }
    }

    //@own: the lengths of a run of tracks and the spacings between them
    double Between(std::size_t axis, std::size_t from, std::size_t to, double Track::* length) const {
        double sum = 0.0;
        for (std::size_t i = from; i < to; ++i) sum += tracks_[axis][i].*length + (i == from ? 0.0 : tracks_[axis][i].spacing);
        return sum;
    }

    // How much a cell can grow: the less, the sooner it is asked.
    //@re D SwiftUI GridLayout.Cache.sizeGenerally()
    std::tuple<double, double, double, int> Flexibility(const Cell& cell) const {
        const Size least = cell.child->SizeThatFits({0.0, 0.0}), most = cell.child->SizeThatFits({kInf, kInf});
        const std::array<bool, 2> proposed{proposal_.width.has_value(), proposal_.height.has_value()};
        double e0 = 0.0, e1 = 0.0, e2 = 0.0;
        if (proposed[kAcross] && proposed[kDown]) {
            const double floor = least.width + least.height;
            e0 = (most.width + most.height) - floor;
            if (e0 == kInf) e1 = std::min(most.width - least.width, most.height - least.height);
            if (e1 == kInf) e2 = -floor;
        } else {
            const std::size_t axis = proposed[kAcross] ? kAcross : kDown;
            e0 = Along(most, axis) - Along(least, axis);
            if (e0 == kInf) e1 = -Along(least, axis);
        }
        return {e0, e1, e2, (cell.unsized[kAcross] && proposed[kAcross]) + (cell.unsized[kDown] && proposed[kDown])};
    }

    //@re D SwiftUI GridLayout.Cache.sizeGenerally()
    void SizeGenerally() {
        struct Entry {
            Cell* cell;
            double priority;
            std::tuple<double, double, double, int> flexibility;
        };
        std::vector<Entry> order;
        for (Cell& cell : cells_) order.push_back({&cell, cell.child->LayoutPriority(), Flexibility(cell)});
        std::stable_sort(order.begin(), order.end(), [](const Entry& a, const Entry& b) { return a.priority != b.priority ? a.priority > b.priority : a.flexibility < b.flexibility; });
        for (std::size_t first = 0; first < order.size();) {
            std::size_t last = first;
            while (last < order.size() && order[last].priority == order[first].priority) ++last;
            for (std::size_t i = first; i < last; ++i)
                for (const std::size_t axis : {kAcross, kDown})
                    for (std::size_t t = order[i].cell->from[axis]; t < order[i].cell->to[axis]; ++t) {
                        tracks_[axis][t].slots += static_cast<int>(order[i].cell->Span(1 - axis));
                        if (order[i].cell->Span(axis) != tracks_[axis].size()) ++tracks_[axis][t].pending;
                    }
            Share(kAcross, proposal_.width), Share(kDown, proposal_.height);
            // Cells as flexible as each other are asked for the same room; what they leave goes to those after them.
            std::size_t waiting = first;
            for (std::size_t i = first; i < last; ++i) {
                if (order[waiting].flexibility < order[i].flexibility)
                    for (; waiting < i; ++waiting) Release(*order[waiting].cell);
                Cell& cell = *order[i].cell;
                Resize(cell, {Offer(cell, kAcross, proposal_.width), Offer(cell, kDown, proposal_.height)});
            }
            for (std::vector<Track>& tracks : tracks_)
                for (Track& t : tracks) t.available = 0.0, t.slots = t.pending = 0;
            first = last;
        }
    }

    //@re D SwiftUI GridLayout.Cache.sizeGenerally()
    void Share(std::size_t axis, std::optional<double> proposed) {
        if (!proposed) return;
        double used = 0.0;
        for (const Track& t : tracks_[axis]) used += t.spacing + t.length;
        for (const Earmark& e : earmarks_[axis]) used += e.length;
        int most = 0;
        for (const Track& t : tracks_[1 - axis]) most = std::max(most, t.slots);
        const double share = std::max((*proposed - used) / most, 0.0);
        for (Track& t : tracks_[axis]) t.available = share;
    }

    //@re D SwiftUI GridLayout.Cache.proposal(for:in:includeAvailable:)
    std::optional<double> Offer(const Cell& cell, std::size_t axis, std::optional<double> proposed) const {
        if (!proposed || *proposed == kInf) return proposed;
        const std::size_t from = cell.from[axis], to = cell.to[axis];
        double settled = Between(axis, from, to, &Track::length);
        for (const Earmark& e : earmarks_[axis])
            if (e.from >= from && e.to <= to) settled += e.length;
        return cell.unsized[axis] ? settled : std::max(settled, Between(axis, from, to, &Track::available));
    }

    // Only the first track of a cell over several has one cell less to wait for.
    //@re D SwiftUI GridLayout.Cache.sizeGenerally()
    void Release(const Cell& cell) {
        for (const std::size_t axis : {kAcross, kDown}) {
            for (std::size_t t = cell.from[axis]; t < cell.to[axis]; ++t) tracks_[axis][t].slots -= static_cast<int>(cell.Span(1 - axis));
            if (cell.Span(axis) == tracks_[axis].size()) continue;
            if (--tracks_[axis][cell.from[axis]].pending == 0) Reassign(axis, cell.from[axis]);
        }
    }

    // What a track that waits for no more cells did not take goes to those that do.
    //@re D SwiftUI GridLayout.Cache.reassignAvailability(in:at:)
    void Reassign(std::size_t axis, std::size_t track) {
        std::vector<Track>& tracks = tracks_[axis];
        const auto waiting = std::ranges::count_if(tracks, [](const Track& t) { return t.pending != 0; });
        if (waiting == 0) return;
        double surplus = tracks[track].available - tracks[track].length;
        tracks[track].available -= surplus;
        for (const Earmark& e : earmarks_[axis]) {
            if (track < e.from || track >= e.to) continue;
            const double taken = std::max(surplus, e.length);
            for (std::size_t t = e.from; t < e.to; ++t)
                if (t != track && tracks[t].pending != 0) tracks[t].available += taken;
            surplus -= taken;
        }
        for (Track& t : tracks)
            if (t.pending != 0) t.available += surplus / static_cast<double>(waiting);
    }

    //@re D SwiftUI GridLayout.Cache.resize(at:proposal:)
    void Resize(Cell& cell, const ProposedSize& proposal) {
        if (cell.proposal && cell.proposal->width == proposal.width && cell.proposal->height == proposal.height) return;
        const bool measured = cell.proposal.has_value();
        const Size size = cell.child->SizeThatFits(proposal);
        cell.proposal = proposal;
        if (measured && size.width == cell.size.width && size.height == cell.size.height) return;
        cell.size = size;
        for (const std::size_t axis : {kAcross, kDown}) Take(axis, Along(size, axis), cell.from[axis], cell.to[axis]);
    }

    //@re D SwiftUI GridLayout.Cache.resize(axis:size:in:)
    void Take(std::size_t axis, double length, std::size_t from, std::size_t to) {
        std::vector<Earmark>& earmarks = earmarks_[axis];
        if (to - from == 1) {
            Track& track = tracks_[axis][from];
            double more = length - track.length;
            if (!(more > 0.0)) return;
            track.length = length;
            // What the track has gained the cells over it need no more.
            for (auto e = earmarks.begin(); e != earmarks.end() && more > 0.0;) {
                if (from < e->from || from >= e->to) {
                    ++e;
                    continue;
                }
                if (more < e->length) {
                    e->length -= more;
                    return;
                }
                more -= e->length, e = earmarks.erase(e);
            }
            return;
        }
        double need = length - Between(axis, from, to, &Track::length);
        for (const Earmark& e : earmarks)
            if (e.from < to && from < e.to) need -= e.length;
        if (!(need > 0.0)) return;
        const auto same = std::ranges::find_if(earmarks, [&](const Earmark& e) { return e.from == from && e.to == to; });
        if (same != earmarks.end()) same->length += need;
        else earmarks.push_back({from, to, need});
    }

    // The tracks that hold nothing yet take what the cells over several need, or all of theirs do; then each cell is told its room.
    //@re D SwiftUI GridLayout.Cache.finalizeSizes()
    void Finish() {
        for (const std::size_t axis : {kAcross, kDown}) {
            for (const Earmark& e : earmarks_[axis]) {
                const auto range = std::span(tracks_[axis]).subspan(e.from, e.to - e.from);
                const auto empty = std::ranges::count_if(range, [](const Track& t) { return t.length == 0.0; });
                const double part = e.length / static_cast<double>(empty != 0 ? empty : std::ssize(range));
                for (Track& t : range)
                    if (empty == 0 || t.length == 0.0) t.length += part;
            }
            earmarks_[axis].clear();
        }
        for (Cell& cell : cells_) {
            const Size room{Between(kAcross, cell.from[kAcross], cell.to[kAcross], &Track::length), Between(kDown, cell.from[kDown], cell.to[kDown], &Track::length)};
            if (room.width == cell.size.width && room.height == cell.size.height) continue;
            cell.proposal = ProposedSize{room.width, room.height};
            cell.size = cell.child->SizeThatFits(*cell.proposal);
        }
    }

    // The cells of a track without an anchor put their guides on one line, and as a group they are where the alignment has them.
    //@re D SwiftUI GridLayout.Cache.applyAlignment(in:)
    void Align(std::size_t axis, AlignmentKey grid) {
        for (std::size_t i = 0; i < tracks_[axis].size(); ++i) {
            const AlignmentKey key = tracks_[axis][i].key.value_or(grid);
            double low = kInf, high = -kInf;
            const auto each = [&](const auto& run) {
                for (Cell& cell : cells_)
                    if (cell.from[axis] == i && !cell.anchor[axis]) run(cell);
            };
            each([&](Cell& cell) {
                double guide = cell.child->AlignmentValue(key, cell.size);
                if (std::isnan(guide)) guide = -kInf;
                cell.offset[axis] = -guide;
                low = std::min(low, -guide), high = std::max(high, Along(cell.size, axis) - guide);
            });
            if (!(low <= high)) continue;
            const double fraction = DefaultAlignmentValue(key, {1.0, 1.0});
            each([&](Cell& cell) { cell.offset[axis] += (tracks_[axis][i].length - (high - low)) * fraction - low; });
        }
        for (Cell& cell : cells_)
            if (cell.anchor[axis]) cell.offset[axis] = *cell.anchor[axis] * (Between(axis, cell.from[axis], cell.to[axis], &Track::length) - Along(cell.size, axis));
    }

    GridOptions options_;
    LayoutDirection direction_;
    ProposedSize proposal_;
    std::vector<Cell> cells_;
    std::vector<const Cell*> table_;
    std::array<std::vector<Track>, 2> tracks_;
    std::array<std::vector<Earmark>, 2> earmarks_;
};

class GridLayout final : public LayoutSpec {
public:
    //@own: a Grid's layout
    explicit GridLayout(GridOptions options) : options_(options) {}
    //@re D SwiftUI GridLayout.sizeThatFits(proposal:subviews:cache:)
    Size SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext& context) const override {
        Solver grid(options_, children, context.direction);
        grid.Propose(proposal);
        return grid.Whole();
    }
    //@re D SwiftUI GridLayout.placeSubviews(in:proposal:subviews:cache:)
    std::vector<Placement> Place(const Rect& bounds, const ProposedSize& proposal, std::span<LayoutChild* const> children, const LayoutContext& context) const override {
        Solver grid(options_, children, context.direction);
        grid.Propose(proposal);
        std::vector<Placement> out;
        for (const Cell& cell : grid.Cells()) {
            const Rect f = grid.Frame(cell);
            out.push_back({{bounds.x + f.x, bounds.y + f.y, f.width, f.height}, *cell.proposal});
        }
        return out;
    }
    //@re D SwiftUI GridLayout.spacing(subviews:cache:)
    Spacing GetSpacing(std::span<LayoutChild* const> children, const LayoutContext& context) const override { return Solver(options_, children, context.direction).Edges(); }
    //@own: a container has no priority of its own
    double LayoutPriority(std::span<LayoutChild* const>) const override { return 0.0; }
    //@own: a grid's guides are its cells' together, even of one
    std::optional<std::size_t> GuideChild(std::size_t) const override { return std::nullopt; }

private:
    GridOptions options_;
};

} // namespace

//@own: see Grid.h
std::vector<Element> Detail::Ungrouped(std::vector<Element> children) {
    if (std::ranges::none_of(children, [](const Element& e) { return e.TraitOf<CellsKey>() != nullptr; })) return children;
    std::vector<Element> out;
    for (Element& child : children) {
        if (const CellsKey::Value* row = child.TraitOf<CellsKey>()) std::ranges::move(CellsOf(child, *row), std::back_inserter(out));
        else out.push_back(std::move(child));
    }
    return out;
}

//@own: a Grid's description: the cells of its rows, each with the row it is of
Element Grid(GridOptions options, std::vector<Element> rows) {
    std::vector<Element> cells;
    std::size_t number = 0;
    for (Element& row : rows) {
        const CellsKey::Value* of = row.TraitOf<CellsKey>();
        if (of)
            for (Element& cell : CellsOf(row, *of)) cells.push_back(std::move(cell).Trait<RowKey>({number, of->options.alignment}));
        else cells.push_back(std::move(row));
        ++number;
    }
    return CustomLayout(std::make_shared<GridLayout>(options), std::move(cells));
}

//@own: a row's description: a view of nothing that carries the cells
Element GridRow(GridRowOptions options, std::vector<Element> cells) {
    LeafOptions leaf;
    leaf.kind = "GridRow";
    leaf.sizing = [](const ProposedSize&) { return Size{}; };
    Element row = Leaf(std::move(leaf));
    const Detail::ElementModel* const model = row.Model().get();
    return std::move(row).Trait<CellsKey>({options, std::move(cells), model});
}

// The counts of several multiply.
//@re D SwiftUI View.gridCellColumns(_:)
Element Element::GridCellColumns(int count) && {
    const int* before = TraitOf<ColumnsKey>();
    return std::move(*this).Trait<ColumnsKey>(before ? *before * count : count);
}
//@re D SwiftUI View.gridCellAnchor(_:)
Element Element::GridCellAnchor(UnitPoint anchor) && { return std::move(*this).Trait<AnchorKey>(anchor); }
//@re D SwiftUI View.gridColumnAlignment(_:)
Element Element::GridColumnAlignment(HorizontalAlignment alignment) && { return std::move(*this).Trait<ColumnAlignmentKey>(alignment); }
//@re D SwiftUI View.gridCellUnsizedAxes(_:)
Element Element::GridCellUnsizedAxes(bool horizontal, bool vertical) && {
    std::array<bool, 2> axes{horizontal, vertical};
    if (const std::array<bool, 2>* before = TraitOf<UnsizedKey>()) axes = {axes[0] || (*before)[0], axes[1] || (*before)[1]};
    return std::move(*this).Trait<UnsizedKey>(axes);
}

} // namespace Glassier::Runtime
