#include <Glassier/Components/ColumnBrowser.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/List.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/SplitView.h>
#include <Glassier/Components/TableView.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Symbol/Name.h>

#include "Components/Table/TableDrawing.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <numeric>
#include <set>
#include <utility>

namespace Glassier::Components {

namespace {

//@re D AppKit sub_18A6D62C4
constexpr double RowHeight = 24.0;
//@re D AppKit -[NSBrowser titleHeight]
constexpr double TitleHeight = 20.0;
//@re D AppKit sub_18A7EA514
constexpr double DividerWidth = 1.0;
// How far a divider is grabbed on each side of it.
//@re D AppKit sub_18A6DBEA4
constexpr double GrabReach = 7.0;
// The cosine of _NSBrowserColumnScrollHelper as a curve of two points.
//@re D AppKit sub_18A7E965C
constexpr double ScrollTime = 0.1;

using Path = std::vector<std::string>;

//@own: the item of a column with an id
const BrowserItem* Find(const std::vector<BrowserItem>& items, const std::string& id) {
    const auto found = std::ranges::find(items, id, &BrowserItem::id);
    return found != items.end() ? &*found : nullptr;
}

// The columns a path opens, the first always, and the item chosen in each.
struct Column {
    std::vector<BrowserItem> items;
    std::string title;
    std::optional<std::string> chosen;
};
//@re D AppKit sub_18A717F0C
std::vector<Column> ColumnsOf(std::vector<BrowserItem> items, const Path& path, std::string title) {
    std::vector<Column> columns{{std::move(items), std::move(title), std::nullopt}};
    for (const std::string& id : path) {
        Column& last = columns.back();
        const BrowserItem* const item = Find(last.items, id);
        if (item == nullptr) break;
        last.chosen = id;
        if (!item->children) break;
        Column next{item->children(), item->title, std::nullopt};
        columns.push_back(std::move(next));
    }
    return columns;
}

// A divider's handle, which sets the width of the column before it, or with Option held of them all.
class HandleInput final : public Runtime::InputHandler {
public:
    //@own: the divider after `column`, among columns as wide as `now`
    HandleInput(Runtime::State<std::vector<double>> widths, Runtime::State<double> pressed, std::size_t column, std::vector<double> now, double least,
                std::function<double(std::size_t)> fit)
        : widths_(std::move(widths)), pressed_(std::move(pressed)), column_(column), now_(std::move(now)), least_(least), fit_(std::move(fit)) {}

    // The handle goes with the divider, so a point is told from where that is now.
    //@re D AppKit -[NSBrowser _continueResizeColumn:withGestureRecognizer:orEvent:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size, int clicks, Runtime::KeyModifiers held) override {
        if (phase == Runtime::PointerPhase::Down) pressed_.Set(point.x);
        if (phase == Runtime::PointerPhase::Down && clicks == 2) return Fit(held);
        if (phase != Runtime::PointerPhase::Drag || clicks == 2) return;
        const double change = std::round(point.x - *pressed_);
        if (change == 0.0) return;
        std::vector<double> next = now_;
        if (held.option) Share(next, change);
        else next[column_] = std::max(next[column_] + change, least_);
        Set(next);
    }
    //@re D AppKit sub_18A6DD880
    std::optional<Runtime::ResizeCursor> Resizes(Point, Size) const override { return now_[column_] > least_ ? Runtime::ResizeCursor::Both : Runtime::ResizeCursor::OnlyRight; }

private:
    // The column to its rows; with Option every one to its own, and with Shift too every one to the widest.
    //@re D AppKit -[NSBrowser _sizeToFitColumn:withModifierFlags:]
    void Fit(Runtime::KeyModifiers held) const {
        std::vector<double> next = now_;
        const auto fit = [&](std::size_t i) { return std::max(fit_(i), least_); };
        if (!held.option) next[column_] = fit(column_);
        else for (std::size_t i = 0; i < next.size(); ++i) next[i] = fit(i);
        if (held.option && held.shift) std::ranges::fill(next, std::ranges::max(next));
        Set(next);
    }
    // The columns up to the divider share what they have together, the first ones taking what is left over, and those after are as wide.
    //@re D AppKit -[NSBrowser _zeroPinnedResizeColumnsBySharingDelta:lastSharingColumn:resizeInfo:]
    void Share(std::vector<double>& next, double change) const {
        const int sharing = static_cast<int>(column_) + 1;
        const int whole = static_cast<int>(std::accumulate(next.begin(), next.begin() + sharing, change));
        for (int i = 0; i < static_cast<int>(next.size()); ++i)
            next[static_cast<std::size_t>(i)] = std::max(static_cast<double>(whole / sharing + (i < whole % sharing ? 1 : 0)), least_);
    }
    //@own: the columns' widths from here on
    void Set(const std::vector<double>& next) const {
        if (next != now_) widths_.Set(next);
    }

    Runtime::State<std::vector<double>> widths_;
    Runtime::State<double> pressed_;
    std::size_t column_;
    std::vector<double> now_;
    double least_;
    std::function<double(std::size_t)> fit_;
};

struct ColumnBrowserView {
    std::vector<BrowserItem> items;
    Runtime::Binding<Path> path;
    ColumnBrowserOptions options;
    Runtime::State<std::vector<double>> widths = std::vector<double>{};   // 0 for one that was not dragged
    Runtime::State<double> pressed = 0.0;
    Runtime::State<int> focused = -1;

    //@re D AppKit sub_18A6D9150
    double WidthOf(std::size_t column) const {
        const std::vector<double> dragged = *widths;
        const double width = column < dragged.size() && dragged[column] > 0.0 ? dragged[column] : options.columnWidth;
        return std::round(std::max(width, options.minimumColumnWidth));
    }

    //@re D AppKit sub_18A7EED30
    static Runtime::Element Row(const BrowserItem& item) {
        using namespace Runtime;
        std::vector<Element> parts;
        if (!item.symbol.empty()) parts.push_back(SymbolImage(item.symbol));
        parts.push_back(Text(item.title).LineLimit(1));
        parts.push_back(Spacer(0.0));
        if (item.children) parts.push_back(SymbolImage("chevron.forward"_symbol).ImageScale(ImageScale::Small).AccessibilityHidden());
        return HStack({.spacing = 6.0}, std::move(parts)).ListRowSeparator(false);
    }

    // The widest of its rows, in what a list has around them.
    //@re D AppKit -[_NSBrowserTableColumnViewController widthThatFits]
    static double FitOf(const Column& column, const Runtime::EnvironmentValues& environment) {
        std::vector<Runtime::Element> rows;
        for (const BrowserItem& item : column.items) rows.push_back(Row(item));
        if (rows.empty()) return 0.0;
        Runtime::Graph graph(Runtime::Element(Runtime::VStack({.spacing = 0.0}, std::move(rows))).FixedSize(true, true), environment);
        graph.Update();
        const TableMetrics metrics = InsetTableMetrics();
        return std::ceil(graph.Layout({0.0, 0.0}).width) + 2.0 * (metrics.rowContentInset + metrics.rowContentPadding) + DividerWidth;
    }

    // The rows chosen in a column: the path's, or in the one after it several.
    //@own: see ColumnBrowserOptions::selection
    std::set<std::string> ChosenIn(std::size_t at, const Column& column) const {
        std::set<std::string> chosen;
        if (column.chosen) chosen.insert(*column.chosen);
        else if (options.selection && at == path.Get().size())
            for (const std::string& id : options.selection->Get())
                if (Find(column.items, id) != nullptr) chosen.insert(id);
        return chosen;
    }

    //@re D AppKit sub_18A7E12A8
    bool Press(std::size_t column, Runtime::Key key) const {
        const bool mirrored = Runtime::Key::Left == key ? rightToLeft : !rightToLeft;
        if (key != Runtime::Key::Left && key != Runtime::Key::Right) return false;
        const BrowserPlace from{path.Get(), column};
        const BrowserPlace to = mirrored ? BrowserForward(items, from) : BrowserBackward(from);
        if (to == from) return true;
        if (to.path != from.path) path.Set(to.path);
        focused.Set(static_cast<int>(to.column));
        return true;
    }
    bool rightToLeft = false;

    //@own: a column: its title over its rows
    Runtime::Element ColumnView(std::size_t at, const Column& column, double height) const {
        using namespace Runtime;
        const double width = WidthOf(at) - DividerWidth;
        std::vector<LazySection> sections{LazySection{.count = column.items.size(),
                                                      .row = [rows = column.items](std::size_t i) { return Row(rows[i]); },
                                                      .id = [rows = column.items](std::size_t i) { return rows[i].id; }}};
        const Binding<std::set<std::string>> chosen([chosen = ChosenIn(at, column)] { return chosen; }, [path = path, selection = options.selection, at](const std::set<std::string>& ids) {
            Path next = path.Get();
            next.resize(std::min(next.size(), at));
            if (ids.size() == 1) next.push_back(*ids.begin());
            if (selection) selection->Set(ids);
            path.Set(std::move(next));
        });
        ListOptions list{.selection = chosen, .allowsMultipleSelection = options.selection.has_value(), .minRowHeight = RowHeight};
        list.text = [rows = column.items](const std::string& id) {
            const auto at = std::ranges::find(rows, id, &BrowserItem::id);
            return at == rows.end() ? std::string() : at->title;
        };
        if (options.activate) list.activate = [activate = options.activate, path = path](const std::string&) { activate(path.Get()); };
        Element rows = List(std::move(sections), std::move(list))
                           .Focused(Binding<bool>([view = *this, at] { return *view.focused == static_cast<int>(at); },
                                                  [view = *this, at](bool on) {
                                                      if (on) view.focused.Set(static_cast<int>(at));
                                                      else if (*view.focused == static_cast<int>(at)) view.focused.Set(-1);
                                                  }))
                           .OnKeyPress([view = *this, at](const KeyPress& press) { return view.Press(at, press.key); })
                           .AccessibilityLabel(column.title);
        const double titles = options.titled ? TitleHeight : 0.0;
        rows = std::move(rows).Frame(width, std::max(height - titles, 0.0));
        // titleBarFontOfSize: at the control's size, on the leading side (_updateNumberOfTitleCellsIfNecessary:).
        const auto title = [&] { return BoldText(column.title).LineLimit(1).Padding(EdgeSet::Horizontal, 2.0).Frame({.width = width, .height = TitleHeight, .alignment = Alignment::Leading()}); };
        Element whole = options.titled ? Element(VStack({.spacing = 0.0}, title(), std::move(rows))) : std::move(rows);
        return HStack({.spacing = 0.0}, std::move(whole), Shape(ShapeKind::Rectangle, SplitGlassDividerColor(Env<AppearanceKey>())).Frame(DividerWidth, height)).Id(std::to_string(at));
    }

    //@re D AppKit sub_18A7E9458
    Runtime::Element body() {
        using namespace Runtime;
        rightToLeft = Env<LayoutDirectionKey>() == LayoutDirection::RightToLeft;
        const auto columns = std::make_shared<const std::vector<Column>>(ColumnsOf(items, path.Get(), options.title));
        return ScrollViewReader([view = *this, columns](const ScrollViewProxy& proxy) -> Element {
            return GeometryReader([view, columns, environment = Runtime::Detail::CurrentEnvironment()](const GeometryProxy& room) -> Element {
                       const double height = room.GetSize().height;
                       std::vector<Element> shown, handles;
                       std::vector<double> now(columns->size());
                       for (std::size_t i = 0; i < now.size(); ++i) now[i] = view.WidthOf(i);
                       double taken = 0.0;   // how far the handle before reaches into the column
                       for (std::size_t i = 0; i < columns->size(); ++i) {
                           const double width = now[i];
                           shown.push_back(view.ColumnView(i, (*columns)[i], height));
                           handles.push_back(Spacer(0.0).Frame(width - taken - GrabReach - DividerWidth, height));
                           handles.push_back(Area(std::make_shared<HandleInput>(view.widths, view.pressed, i, now, view.options.minimumColumnWidth, [columns, environment](std::size_t i) { return FitOf((*columns)[i], environment); })).Frame(2.0 * GrabReach + DividerWidth, height));
                           taken = GrabReach;
                       }
                       Element row = HStack({.spacing = 0.0}, std::move(shown)).Overlay(HStack({.spacing = 0.0}, std::move(handles)), Alignment::TopLeading());
                       return ScrollContainer{{.horizontal = true, .vertical = false}, std::move(row)};
                   })
                .OnChange(columns->size(), [proxy, last = columns->size() - 1] {
                    WithAnimation(Animation::TimingCurve(0.3642, 0.0, 0.6358, 1.0, ScrollTime), [&] { proxy.ScrollTo(std::to_string(last)); });
                });
        });
    }
};

} // namespace

//@re D AppKit sub_18A7E0EE8
BrowserPlace BrowserForward(const std::vector<BrowserItem>& items, BrowserPlace from) {
    const std::vector<Column> columns = ColumnsOf(items, from.path, {});
    if (from.column >= columns.size()) return from;
    const Column& here = columns[from.column];
    from.path.resize(std::min(from.path.size(), from.column + 1));
    if (!here.chosen) {
        if (!here.items.empty()) from.path.resize(from.column), from.path.push_back(here.items.front().id);
        return from;
    }
    const BrowserItem& item = *Find(here.items, *here.chosen);
    if (item.children) {
        if (columns[from.column + 1].items.empty()) return from;
        from.path.push_back(columns[from.column + 1].items.front().id), ++from.column;
        return from;
    }
    const std::size_t next = static_cast<std::size_t>(&item - here.items.data()) + 1;
    if (next < here.items.size()) from.path.back() = here.items[next].id;
    return from;
}

//@re D AppKit sub_18A7E1180
BrowserPlace BrowserBackward(BrowserPlace from) {
    if (from.column == 0) return from;
    from.path.resize(std::min(from.path.size(), from.column)), --from.column;
    return from;
}

//@own: see the header
Runtime::Element ColumnBrowser(std::vector<BrowserItem> items, Runtime::Binding<std::vector<std::string>> path, ColumnBrowserOptions options) {
    return ColumnBrowserView{std::move(items), std::move(path), std::move(options)};
}

} // namespace Glassier::Components
