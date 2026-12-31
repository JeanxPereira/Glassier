#include "RowsInput.h"
#include "TableDrawing.h"

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/WindowActions.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

using RowIds = std::set<std::string>;

//@own: what a row is known by
std::string IdOf(const std::vector<TableRow>& rows, std::size_t row) { return rows[row].id.empty() ? std::to_string(row) : rows[row].id; }

// One single column takes the uniform insets (wantsUniformInsetsForSingleColumn): its first row rowContentInset (10) below the top;
// several take topPadding (5).
//@re D AppKit -[NSTableViewStyleData _updateProperties]
double TopInset(const TableMetrics& m, std::size_t columns) { return columns == 1 ? m.rowContentInset : m.topPadding; }
//@re D AppKit -[NSTableViewStyleData _updateProperties]
double BottomInset(const TableMetrics& m, std::size_t columns) { return columns == 1 ? m.rowContentInset : m.bottomPadding; }

// What a table keeps between two events, whichever description of its view they come to.
struct TableState : RowsState {
    std::vector<double> widths;   // the columns' as the person left them, by the program's numbers; empty: their own
    std::optional<std::size_t> pressed;   // the header's
    bool inside = false;          // the pointer still over it
    struct Resize {
        std::size_t column = 0;
        double from = 0.0, width = 0.0;
    };
    std::optional<Resize> resize;
    // A column on its way to another place: the point of it that is under the pointer, as the distance from its place's x.
    struct Drag {
        std::size_t source = 0;
        double grab = 0.0, by = 0.0;
    };
    Point down{};                 // where the header was pressed, and where the pointer was last
    double last = 0.0;
    bool clicks = false;          // the press may only end in a click now
    std::optional<Drag> drag;
    std::optional<std::size_t> settling;   // the column let go last
};

// The columns as the person has them: those that show, in their order and with their widths.
struct ArrangedColumns {
    std::vector<TableColumn> columns;
    std::vector<std::size_t> source;
};
//@own: see the struct
ArrangedColumns Arrange(const std::vector<TableColumn>& described, const TableOptions& options, const std::vector<double>& widths) {
    ArrangedColumns out;
    out.source = TableColumnOrder(described, options.customization ? options.customization->Get() : TableCustomization{}, false);
    for (const std::size_t i : out.source) {
        out.columns.push_back(described[i]);
        if (widths.size() == described.size()) out.columns.back().width = widths[i];
    }
    return out;
}

// What the table's two handlers work on: its rows as described last, and the options.
struct TableModel {
    std::shared_ptr<const TableShared> table;
    TableOptions options;
    Runtime::Binding<RowIds> selection;
    std::shared_ptr<TableState> state;
    std::shared_ptr<ScrollModel> scroll;
    std::vector<TableColumn> described;   // the program's columns

    const std::vector<TableRow>& Rows() const { return *table->rows; }
    //@own: a row's top in what scrolls
    double RowTop(int row) const {
        const TableMetrics m = InsetTableMetrics();
        return TopInset(m, table->columns.size()) + m.rowHeight * row;
    }
    //@own: the row at a height of what scrolls, before the first or past the last where there is none
    int RowAt(double y) const { return static_cast<int>(std::floor((y - RowTop(0)) / InsetTableMetrics().rowHeight)); }
};

// The table's rows, in the outline column's triangle a press expands or collapses.
class TableRowsInput final : public RowsInput {
public:
    //@own: the input over the view's state
    TableRowsInput(TableModel model, Runtime::State<bool> focused, bool enabled)
        : RowsInput({model.selection, model.options.allowsMultipleSelection, model.options.selectable, model.options.activate, {}, Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft,
                     [rows = model.table->rows](int row) { return (*rows)[static_cast<std::size_t>(row)].cells; }, !Runtime::Env<ReduceMotionKey>()}, model.state, model.scroll, std::move(focused), enabled), model_(std::move(model)) {}

protected:
    int Count() const override { return static_cast<int>(model_.Rows().size()); }
    std::string IdOf(int row) const override { return Components::IdOf(model_.Rows(), static_cast<std::size_t>(row)); }
    int RowAt(double y) const override { return model_.RowAt(y); }
    void Reveal(int row, bool smooth) const override { model_.scroll->Reveal(model_.RowTop(row), model_.RowTop(row + 1), Axis::Vertical, smooth); }

    //@re D AppKit -[NSOutlineView _frameOfOutlineCellAtRow:]
    bool Takes(int at, Point point, double width) const override {
        const TableRow& row = model_.Rows()[static_cast<std::size_t>(at)];
        if (!row.expandable || !model_.options.expand || model_.table->columns.empty()) return false;
        const TableMetrics m = InsetTableMetrics();
        const auto outlined = std::ranges::find(model_.table->source, std::size_t{0});
        if (outlined == model_.table->source.end()) return false;
        const TableColumnPlace place = PlaceTableColumns(model_.table->columns, m, width)[static_cast<std::size_t>(outlined - model_.table->source.begin())];
        const Rect triangle = OutlineDisclosureFrame(m, place.x, place.width, {0.0, 0.0, width, m.rowHeight}, row.level);
        if (point.x < triangle.x || point.x >= triangle.x + triangle.width) return false;
        const std::string id = IdOf(at);
        model_.options.expand(id, !row.expanded);
        return true;
    }

    bool Opens() const override { return static_cast<bool>(model_.options.expand); }
    Level LevelOf(int at) const override {
        const TableRow& row = model_.Rows()[static_cast<std::size_t>(at)];
        return {row.level, row.expandable, row.expanded};
    }
    // Seam OutlineExpandChildren: Option, which has the children too.
    //@own: each told to the program
    void Expand(const std::vector<std::string>& ids, bool open, bool) const override {
        for (const std::string& id : ids) model_.options.expand(id, open);
    }

private:
    TableModel model_;
};

// The header's pointer: its columns' edges change their widths, a click on a column sorts by it, and one that is dragged goes to another place.
class TableHeaderInput final : public Runtime::InputHandler {
public:
    //@own: the input over the view's state
    TableHeaderInput(TableModel model, Runtime::State<int> tick, bool enabled) : model_(std::move(model)), tick_(std::move(tick)), enabled_(enabled) {}

    // A double click on an edge fits the column to its rows and goes on as a drag of it. Widths go by whole device pixels.
    //@re D AppKit -[NSTableHeaderView mouseDown:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override {
        using Phase = Runtime::PointerPhase;
        if (!enabled_ || phase == Phase::Move || phase == Phase::Leave) return;
        TableState& state = *model_.state;
        // As they are now: more than one event may come before the table is described again.
        const ArrangedColumns now = Arrange(model_.described, model_.options, state.widths);
        const std::vector<TableColumn>& columns = now.columns;
        const std::vector<TableColumnPlace> places = PlaceTableColumns(columns, InsetTableMetrics(), size.width);
        if (state.drag) {
            if (phase == Phase::Drag) return Move(now, places, point, size.width);
            state.settling = state.drag->source;
            Runtime::WithAnimation(Settles(), [&] { state.drag.reset(), Changed(); });
            return;
        }
        if (phase == Phase::Down) {
            state.pressed.reset(), state.resize.reset(), state.settling.reset();
            state.down = point, state.last = point.x, state.clicks = !model_.options.customization || modifiers.shift || modifiers.control;
            if (const std::optional<std::size_t> edge = TableResizeColumnAt(columns, places, point.x)) {
                double width = columns[*edge].width;
                if (const double fit = clicks == 2 ? Fit(*edge) : 0.0; fit > 0.0) width = SetWidth(now, places, *edge, fit);
                state.resize = {*edge, point.x, width};
                return;
            }
            for (std::size_t i = 0; i < places.size(); ++i)
                if (point.x >= places[i].x && point.x < places[i].x + places[i].width) state.pressed = i, state.inside = true, Changed();
            return;
        }
        if (state.resize) {
            const double scale = model_.table->scale;
            if (phase == Phase::Drag) SetWidth(now, places, state.resize->column, state.resize->width + std::floor(point.x * scale) / scale - std::floor(state.resize->from * scale) / scale);
            else state.resize.reset();
            return;
        }
        if (!state.pressed || *state.pressed >= places.size()) return state.pressed.reset();
        const std::size_t column = *state.pressed;
        const bool inside = point.x >= places[column].x && point.x < places[column].x + places[column].width && point.y >= 0.0 && point.y < size.height;
        if (phase == Phase::Drag) {
            constexpr double kSlop = 7.0;
            if (!inside && std::abs(point.y - state.down.y) >= kSlop) state.clicks = true;
            if (!state.clicks && columns[column].reorders && std::abs(point.x - state.down.x) >= kSlop) {
                // Each column keeps the width it shows, the last one too.
                Keep(now, places);
                state.drag = TableState::Drag{now.source[column], state.down.x - places[column].x, 0.0};
                state.pressed.reset(), state.inside = false;
                return Move(now, places, point, size.width);
            }
            if (std::exchange(state.inside, inside) != inside) Changed();
            return;
        }
        state.pressed.reset();
        Changed();
        if (phase != Phase::Up || !inside || modifiers.control || modifiers.shift || columns[column].sort.empty() || !model_.options.sort) return;
        model_.options.sort->Set(TableSortClick(model_.options.sort->Get(), columns[column].sort));
    }

    //@re D AppKit -[NSTableHeaderView _resizeCursorForTableColumn:]
    std::optional<Runtime::ResizeCursor> Resizes(Point point, Size size) const override {
        if (!enabled_) return std::nullopt;
        const std::vector<TableColumn>& columns = model_.table->columns;
        if (model_.state->drag) return std::nullopt;
        std::optional<std::size_t> column;
        if (model_.state->resize) column = model_.state->resize->column;
        else if (!model_.state->pressed) column = TableResizeColumnAt(columns, PlaceTableColumns(columns, InsetTableMetrics(), size.width), point.x);
        if (!column || *column >= columns.size()) return std::nullopt;
        const TableColumn& c = columns[*column];
        return c.width <= c.minWidth ? Runtime::ResizeCursor::OnlyRight : c.width >= c.maxWidth ? Runtime::ResizeCursor::OnlyLeft : Runtime::ResizeCursor::Both;
    }

private:
    // Of more than 2000 rows, those that show (AppKit takes some of the others at random, seam TableFitSample). Cells that are views fit nothing.
    //@re D AppKit -[NSTableView _sizeToFitWidthOfColumn:]
    double Fit(std::size_t column) const {
        if (model_.options.cell) return 0.0;
        const int count = static_cast<int>(model_.Rows().size());
        if (count <= 2000) return TableFitWidth(*model_.table, column, 0, static_cast<std::size_t>(count));
        const double top = model_.scroll->Offset();
        const auto row = [&](double y) { return static_cast<std::size_t>(std::clamp(model_.RowAt(y), 0, count - 1)); };
        return TableFitWidth(*model_.table, column, row(top), row(top + model_.scroll->Viewport().height) + 1);
    }
    //@own: a column's width kept, and the table described again; the width it took
    double SetWidth(const ArrangedColumns& now, const std::vector<TableColumnPlace>& places, std::size_t column, double wanted) {
        const double width = TableColumnResize(now.columns, places, column, wanted);
        if (std::exchange(Widths()[now.source[column]], width) != width) Changed();
        return width;
    }
    //@own: the widths the person left, the program's own at first
    std::vector<double>& Widths() {
        std::vector<double>& widths = model_.state->widths;
        if (widths.size() != model_.described.size()) {
            widths.clear();
            for (const TableColumn& c : model_.described) widths.push_back(c.width);
        }
        return widths;
    }
    //@own: every column's width as it shows
    void Keep(const ArrangedColumns& now, const std::vector<TableColumnPlace>& places) {
        std::vector<double>& widths = Widths();
        for (std::size_t i = 0; i < places.size(); ++i) widths[now.source[i]] = places[i].width - (i + 1 < places.size() ? InsetTableMetrics().intercellSpacing.width : 0.0);
    }
    //@re D AppKit -[NSTableRowData didMoveFromColumn:toColumn:]
    static Runtime::Animation Settles() { return Runtime::Animation::EaseOut(0.1); }

    // The column goes with the pointer inside the table; past the middle of others it takes the furthest's place, and is then held by its own middle.
    //@re D AppKit -[NSTableHeaderView _reorderColumn:withEvent:]
    void Move(const ArrangedColumns& now, const std::vector<TableColumnPlace>& places, Point point, double width) {
        TableState& state = *model_.state;
        TableState::Drag& drag = *state.drag;
        const bool right = point.x >= std::exchange(state.last, point.x);
        const auto found = std::ranges::find(now.source, drag.source);
        if (found == now.source.end()) return state.drag.reset(), Changed();
        const auto at = static_cast<std::size_t>(found - now.source.begin());
        const auto by = [&](const std::vector<TableColumnPlace>& in, std::size_t i) {
            const double least = in.front().x - in[i].x;
            return std::clamp(point.x - drag.grab - in[i].x, least, std::max(least, in.back().x + in.back().width - in[i].x - in[i].width));
        };
        drag.by = by(places, at);
        const std::size_t to = TableColumnTarget(places, at, drag.by, right);
        if (to == at) return Changed();
        TableCustomization next = model_.options.customization->Get();
        std::vector<std::size_t> order = TableColumnOrder(model_.described, next, true);
        std::erase(order, drag.source);
        order.insert(std::ranges::find(order, now.source[to]) + (to > at ? 1 : 0), drag.source);
        next.order.clear();
        for (const std::size_t i : order) next.order.push_back(TableColumnId(model_.described[i]));
        Runtime::WithAnimation(Settles(), [&] {
            model_.options.customization->Set(std::move(next));
            const ArrangedColumns after = Arrange(model_.described, model_.options, state.widths);
            const std::vector<TableColumnPlace> moved = PlaceTableColumns(after.columns, InsetTableMetrics(), width);
            if (const auto now_at = std::ranges::find(after.source, drag.source); now_at != after.source.end()) {
                const auto i = static_cast<std::size_t>(now_at - after.source.begin());
                drag.grab = moved[i].width * 0.5, drag.by = by(moved, i);
            }
            Changed();
        });
    }
    void Changed() { tick_.Update([](int& tick) { ++tick; }); }

    TableModel model_;
    Runtime::State<int> tick_;
    bool enabled_;
};

// Hide for the column under the pointer, then each titled column with a mark where it shows, and Show All where one does not. The last that shows
// is not hidden.
//@re D AppKit -[NSTableView _columnVisibilityMenuForEvent:]
std::vector<MenuItem> ColumnsMenu(const std::vector<TableColumn>& columns, const Runtime::Binding<TableCustomization>& customization, std::optional<std::size_t> under) {
    const TableCustomization now = customization.Get();
    const std::size_t showing = TableColumnOrder(columns, now, false).size();
    const auto toggle = [&customization](std::string id) {
        return [customization, id = std::move(id)] {
            TableCustomization next = customization.Get();
            if (next.hidden.erase(id) == 0) next.hidden.insert(id);
            customization.Set(std::move(next));
        };
    };
    std::vector<MenuItem> items;
    if (std::ranges::none_of(columns, [](const TableColumn& c) { return c.hides && !c.title.empty(); })) return items;
    if (under && columns[*under].hides && !columns[*under].title.empty() && showing > 1) {
        items.push_back({.title = "Hide “%@”"_localized(columns[*under].title), .action = toggle(TableColumnId(columns[*under]))});
        items.push_back(MenuItem::Separator());
    }
    std::vector<std::string> away;
    for (const std::size_t i : TableColumnOrder(columns, now, true)) {
        const TableColumn& column = columns[i];
        const std::string& id = TableColumnId(column);
        const bool hidden = now.hidden.contains(id);
        if (hidden && column.hides) away.push_back(id);
        if (!column.title.empty()) items.push_back({.title = column.title, .enabled = column.hides && (hidden || showing > 1), .checked = !hidden, .action = toggle(id)});
    }
    if (!away.empty()) {
        items.push_back(MenuItem::Separator());
        items.push_back({.title = "Show All"_localized, .action = [customization, away] {
                             TableCustomization next = customization.Get();
                             for (const std::string& id : away) next.hidden.erase(id);
                             customization.Set(std::move(next));
                         }});
    }
    return items;
}

// The program's views of a row over the row, each in its cell.
class TableCellsLayout final : public Runtime::LayoutSpec {
public:
    TableCellsLayout(std::shared_ptr<const TableShared> table, std::vector<std::size_t> columns, int level) : table_(std::move(table)), columns_(std::move(columns)), level_(level) {}
    //@own: the row's size
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const>, const Runtime::LayoutContext&) const override {
        return {proposal.width.value_or(0.0), proposal.height.value_or(0.0)};
    }
    //@own: a view as large as its cell lets it be, leading and centred
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        const std::vector<TableColumnPlace> places = PlaceTableColumns(table_->columns, InsetTableMetrics(), bounds.width);
        std::vector<Runtime::Placement> out;
        for (std::size_t i = 0; i < children.size(); ++i) {
            const std::size_t source = table_->source[columns_[i]];
            const auto [x, width] = TableCellSpan(*table_, places[columns_[i]], source, level_);
            const double by = table_->lift && table_->lift->held && table_->lift->source == source ? table_->lift->by : 0.0;
            const Runtime::ProposedSize room{width, bounds.height};
            const Size size = children[i]->SizeThatFits(room);
            out.push_back({{bounds.x + x + by, bounds.y + (bounds.height - size.height) * 0.5, size.width, size.height}, room});
        }
        return out;
    }

private:
    std::shared_ptr<const TableShared> table_;
    std::vector<std::size_t> columns_;
    int level_;
};

// The columns' headers, buttons that sort by them.
//@re D AppKit -[NSTableHeaderCell accessibilityRoleAttribute]
void DescribeHeader(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const TableHeaderDrawing& d = *static_cast<const TableHeaderDrawing*>(item.payload.get());
    const std::vector<TableColumn>& columns = d.table->columns;
    const std::vector<TableColumnPlace> places = PlaceTableColumns(columns, InsetTableMetrics(), item.frame.width);
    node.role = Runtime::AccessibilityRole::Group;
    for (std::size_t i = 0; i < columns.size() && i < places.size(); ++i) {
        Runtime::AccessibilityNode& column = node.children.emplace_back();
        column.role = Runtime::AccessibilityRole::ColumnHeader, column.label = columns[i].title;
        column.frame = {places[i].x, 0.0, places[i].width, item.frame.height};
        column.position = static_cast<int>(i) + 1, column.count = static_cast<int>(columns.size());
        if (!columns[i].sort.empty()) column.press = Runtime::AccessibilityClick(item, {places[i].x + places[i].width * 0.5, item.frame.height * 0.5});
    }
}

//@own: a leaf of the table as wide as it is proposed, its columns' width where nothing is
Runtime::Element TableLeaf(const char* kind, double width, double height, std::shared_ptr<const void> payload, std::shared_ptr<Runtime::InputHandler> input,
                           Runtime::AccessibilityDescribe describe = nullptr, std::vector<double> values = {}) {
    Runtime::LeafOptions leaf;
    leaf.kind = kind, leaf.values = std::move(values);
    leaf.sizing = [width, height](const Runtime::ProposedSize& p) { return Size{p.width.value_or(width), height}; };
    leaf.payload = std::move(payload), leaf.input = std::move(input), leaf.describe = describe;
    return Runtime::Leaf(std::move(leaf));
}

struct TableView {
    std::vector<TableColumn> columns;
    std::shared_ptr<const std::vector<TableRow>> rows;
    TableOptions options;
    Runtime::State<RowIds> chosen = RowIds{};
    Runtime::State<std::shared_ptr<TableState>> state = std::make_shared<TableState>();
    Runtime::State<std::shared_ptr<ScrollModel>> scroll = std::make_shared<ScrollModel>();
    Runtime::State<bool> focused = false;
    Runtime::State<int> tick = 0;   // written when `state` has something else to draw
    Runtime::Element body();
};

//@own: the header over the rows in a scroll view, on the table's background
Runtime::Element TableView::body() {
    (void)*tick;
    const TableMetrics m = InsetTableMetrics();
    auto shared = std::make_shared<TableShared>();
    ArrangedColumns arranged = Arrange(columns, options, (*state)->widths);
    shared->columns = std::move(arranged.columns), shared->source = std::move(arranged.source), shared->rows = rows;
    if (const auto& drag = (*state)->drag) shared->lift = TableShared::Lift{drag->source, drag->by, true};
    else if ((*state)->settling) shared->lift = TableShared::Lift{*(*state)->settling, 0.0, false};
    const std::vector<double> values = options.customization ? TableColumnValues(*shared, TableColumnOrder(columns, options.customization->Get(), true)) : std::vector<double>{};
    shared->outline = std::ranges::any_of(*rows, [](const TableRow& row) { return row.expandable || row.level > 0; });
    if (const auto art = Runtime::Env<ControlArtKey>()) shared->look = art->Table(Runtime::Env<AppearanceKey>());
    shared->measure = Runtime::Env<LabelMeasureKey>(), shared->scale = Runtime::Env<DisplayScaleKey>();

    const bool enabled = shared->enabled = Runtime::Env<IsEnabledKey>();
    const TableModel model{shared, options, options.selection ? *options.selection : Runtime::Binding<RowIds>(chosen), *state, *scroll, columns};
    double width = 2.0 * m.rowContentInset;
    for (const TableColumn& c : shared->columns) width += c.width;
    if (!shared->columns.empty()) width += m.intercellSpacing.width * static_cast<double>(shared->columns.size() - 1);

    auto header = std::make_shared<TableHeaderDrawing>();
    header->table = shared;
    if ((*state)->inside) header->pressed = (*state)->pressed;
    if (options.sort)
        if (const std::vector<TableSort> sort = options.sort->Get(); !sort.empty()) header->sort = sort.front();

    Runtime::LazySection section;
    section.count = rows->size();
    section.row = [shared = std::shared_ptr<const TableShared>(shared), selected = model.selection.Get(), emphasized = *focused && Runtime::Env<AppearsActiveKey>(), cell = options.cell, width, values,
                   height = m.rowHeight, select = model.selection, selectable = options.selectable, expand = options.expand](std::size_t i) -> Runtime::Element {
        const TableRow& row = (*shared->rows)[i];
        const std::string id = IdOf(*shared->rows, i);
        auto drawing = std::make_shared<TableRowDrawing>();
        drawing->table = shared, drawing->row = i, drawing->selected = selected.contains(id), drawing->emphasized = drawing->selected && emphasized;
        std::vector<Runtime::Element> views;
        std::vector<std::size_t> at;
        if (cell) {
            const Color text = !shared->look ? Color{} : drawing->emphasized ? shared->look->emphasizedText : shared->look->text;
            drawing->drawn.resize(shared->columns.size());
            for (std::size_t c = 0; c < shared->columns.size(); ++c)
                if (std::optional<Runtime::Element> view = cell({id, shared->source[c], drawing->selected, drawing->emphasized, text})) {
                    const bool lifted = shared->lift && shared->lift->source == shared->source[c];
                    if (lifted) view = std::move(*view).Opacity(shared->lift->held ? TableLiftOpacity : 1.0).ZIndex(1.0);
                    // Each is known by its column, whose place may change.
                    if (!values.empty()) view = std::move(*view).Id("column" + std::to_string(shared->source[c]));
                    views.push_back(std::move(*view)), at.push_back(c), drawing->drawn[c] = true;
                }
        }
        Runtime::Element leaf = TableLeaf(TableRowKind, width, height, drawing, nullptr, nullptr, values);
        if (!views.empty()) leaf = std::move(leaf).Overlay(Runtime::CustomLayout(std::make_shared<TableCellsLayout>(shared, std::move(at), row.level), std::move(views)));
        Runtime::AccessibilityProperties said{.role = Runtime::AccessibilityRole::Row, .selected = drawing->selected, .position = static_cast<int>(i) + 1, .count = static_cast<int>(shared->rows->size())};
        std::string label;
        for (const std::string& text : row.cells)
            if (!text.empty()) label += (label.empty() ? "" : ", ") + text;
        if (!label.empty()) said.label = std::move(label);
        said.select = [select, selectable, id] {
            if (!selectable || selectable(id)) select.Set({id});
        };
        if (row.expandable) said.expanded = row.expanded;
        if (row.expandable && expand) said.expand = [expand, id](bool opens) { expand(id, opens); };
        return std::move(leaf).Accessibility(std::move(said)).Id(id);
    };
    Runtime::Element content = Runtime::LazyVStack({.alignment = Runtime::HorizontalAlignment::Leading, .spacing = 0.0}, {std::move(section)})
                                   .Padding(Runtime::EdgeInsets{TopInset(m, columns.size()), 0.0, BottomInset(m, columns.size()), 0.0});
    // The rows' place takes the pointer and the keys whichever of them show; a view in a cell is over it.
    Runtime::FlexFrameOptions whole;
    whole.idealHeight = model.RowTop(static_cast<int>(rows->size())) + BottomInset(m, columns.size());
    Runtime::Element body = Runtime::Element(ScrollContainer{{.model = *scroll}, std::move(content)}).Background(Area(std::make_shared<TableRowsInput>(model, focused, enabled))).Frame(whole);
    // The dragged column's two edges, as high as what shows of the rows.
    if (shared->lift && shared->lift->held && shared->look)
        body = Runtime::GeometryReader([shared = std::shared_ptr<const TableShared>(shared), body](const Runtime::GeometryProxy& room) -> Runtime::Element {
            for (const auto& [at, column] : ShownTableColumns(*shared, {}, room.GetSize().width)) {
                if (column.source != shared->lift->source) continue;
                const auto edge = [&](double x) { return Shape(ShapeKind::Rectangle, shared->look->grid).Frame(1.0, room.GetSize().height).Offset(x, 0.0).Opacity(TableLiftOpacity); };
                const double x = column.place.x + shared->lift->by;
                return Runtime::Element(body).Overlay(Runtime::ZStack({Runtime::Alignment::TopLeading()}, edge(x), edge(x + column.place.width - 1.0)), Runtime::Alignment::TopLeading());
            }
            return body;
        });
    const Runtime::EdgeInsets safe = Runtime::Env<Runtime::SafeAreaInsetsKey>();
    Runtime::Element headers = TableLeaf(TableHeaderKind, width, TableHeaderHeight, header, std::make_shared<TableHeaderInput>(model, tick, enabled), DescribeHeader, values);
    if (options.customization && enabled) {
        Runtime::Responder responder;
        responder.secondary = [columns = columns, options = options, shared = std::shared_ptr<const TableShared>(shared), present = Runtime::Env<MenuPresenterKey>(), tint = Runtime::Env<Runtime::TintKey>(),
                               rightToLeft = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft](Point at, Point in, Size) {
            if (!present) return;
            std::optional<std::size_t> under;
            const std::vector<TableColumnPlace> places = PlaceTableColumns(shared->columns, InsetTableMetrics(), std::numeric_limits<float>::max());
            for (std::size_t i = 0; i < places.size(); ++i)
                if (in.x >= places[i].x && in.x < places[i].x + places[i].width) under = shared->source[i];
            MenuRequest request;
            request.items = ColumnsMenu(columns, *options.customization, under);
            if (request.items.empty()) return;
            request.at = at, request.rightToLeft = rightToLeft, request.tint = tint;
            (*present)(std::move(request));
        };
        headers = std::move(headers).Responds(std::move(responder));
    }
    Runtime::Element table = Runtime::VStack({Runtime::HorizontalAlignment::Leading, 0.0}, std::move(headers),
                                             std::move(body).Environment<Runtime::SafeAreaInsetsKey>({}).Environment<Runtime::UnderTopBarKey>(0.0))
                                 .Accessibility({.role = shared->outline ? Runtime::AccessibilityRole::Outline : Runtime::AccessibilityRole::Table})
                                 .Padding(safe);
    return shared->look ? std::move(table).Background(Shape(ShapeKind::Rectangle, shared->look->background)) : std::move(table);
}

} // namespace

//@own: Table over columns and rows
Runtime::Element TableOver(std::vector<TableColumn> columns, TableRows rows, TableOptions options) {
    return TableView{std::move(columns), std::move(rows), std::move(options)};
}

//@own: the same over rows of its own
Runtime::Element Table(std::vector<TableColumn> columns, std::vector<TableRow> rows, TableOptions options) {
    return TableOver(std::move(columns), std::make_shared<const std::vector<TableRow>>(std::move(rows)), std::move(options));
}

} // namespace Glassier::Components
