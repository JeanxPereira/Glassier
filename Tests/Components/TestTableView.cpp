#include <doctest/doctest.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/TableView.h>
#include <Glassier/Components/WindowActions.h>
#include <Glassier/Runtime/Shared.h>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("TableView: an automatic table resolves by where it sits") {
    CHECK(TableEffectiveStyle(TableStyle::Automatic) == 3);
    CHECK(TableEffectiveStyle(TableStyle::Automatic, {.inSidebar = true}) == 5);
    CHECK(TableEffectiveStyle(TableStyle::Automatic, {.borderedScrollView = true}) == 2);
    CHECK(TableEffectiveStyle(TableStyle::Inset, {}, true) == 4);
    CHECK(TableEffectiveStyle(TableStyle::Plain) == 1);
}

TEST_CASE("TableView: the outline indents 15 and 13 a level, the triangle 2 in") {
    const TableMetrics m = TableMetricsFor(3, true);
    CHECK(OutlineContentIndentation(m, 0) == 15.0);
    CHECK(OutlineContentIndentation(m, 2) == 41.0);
    const Rect f = OutlineDisclosureFrame(m, 10.0, 200.0, {0.0, 10.0, 300.0, 24.0}, 1);
    CHECK(f.x == 25.0);
    CHECK(f.width == 13.0);
    CHECK(f.height == 24.0);
}

TEST_CASE("TableView: clicks select, toggle, range, and defer inside a multiple selection") {
    const TableSelectionRules rules{.rowCount = 6, .allowsMultipleSelection = true};
    TableSelection s = TableClick({}, 2, false, false, rules);
    CHECK(s.rows == std::set<int>{2});
    s = TableClick(s, 4, false, true, rules);
    CHECK(s.rows == std::set<int>{2, 3, 4});
    CHECK(s.anchor == 2);
    s = TableClick(s, 3, true, false, rules);
    CHECK(s.rows == std::set<int>{2, 4});
    bool deferred = false;
    const TableSelection kept = TableClick(s, 4, false, false, rules, &deferred);
    CHECK(deferred);
    CHECK(kept.rows == s.rows);
    CHECK(TableClick(s, std::nullopt, false, false, rules).rows.empty());
}

TEST_CASE("TableView: a Shift-click inside the selection drops the run beyond it, the anchor stays") {
    const TableSelectionRules rules{.rowCount = 8, .allowsMultipleSelection = true};
    TableSelection s = TableClick({{2, 3, 4, 5}, 2}, 3, false, true, rules);
    CHECK(s.rows == std::set<int>{2, 3});
    CHECK(s.anchor == 2);
    s = TableClick({{0, 1, 4}, 4}, 6, false, true, rules);
    CHECK(s.rows == std::set<int>{0, 1, 4, 5, 6});
    s = TableClick({{3, 4, 5}, 4}, 1, false, true, rules);
    CHECK(s.rows == std::set<int>{1, 2, 3, 4});
}

TEST_CASE("TableView: the triangle keeps its shift only while the indentation fits the column") {
    const TableMetrics m = TableMetricsFor(3, true);
    CHECK(OutlineDisclosureFrame(m, 10.0, 40.0, {0.0, 0.0, 300.0, 24.0}, 1).x == 25.0);
    CHECK(OutlineDisclosureFrame(m, 10.0, 40.0, {0.0, 0.0, 300.0, 24.0}, 2).x == 12.0);
}

TEST_CASE("TableView: arrows move one selectable row without wrapping, Command jumps") {
    TableSelectionRules rules{.rowCount = 5, .selectable = [](int r) { return r != 2; }};
    CHECK(TableArrow({}, false, false, false, rules).rows == std::set<int>{0});
    CHECK(TableArrow({}, true, false, false, rules).rows == std::set<int>{4});
    CHECK(TableArrow({{1}, 1}, false, false, false, rules).rows == std::set<int>{3});
    CHECK(TableArrow({{4}, 4}, false, false, false, rules).rows == std::set<int>{4});
    CHECK(TableArrow({{3}, 3}, true, false, true, rules).rows == std::set<int>{0});
}

TEST_CASE("TableView: Shift-arrows grow from the anchor and shrink back") {
    const TableSelectionRules rules{.rowCount = 6, .allowsMultipleSelection = true};
    TableSelection s{{2}, 2};
    s = TableArrow(s, false, true, false, rules);
    s = TableArrow(s, false, true, false, rules);
    CHECK(s.rows == std::set<int>{2, 3, 4});
    s = TableArrow(s, true, true, false, rules);
    CHECK(s.rows == std::set<int>{2, 3});
    CHECK(s.anchor == 2);
}

TEST_CASE("TableView: a drag selects from the press to the pointer, over what was there with Command or Shift") {
    const TableSelectionRules rules{.rowCount = 8, .allowsMultipleSelection = true, .selectable = [](int r) { return r != 4; }};
    CHECK(TableDrag({{7}, 7}, 2, 5, false, false, rules).rows == std::set<int>{2, 3, 5});
    CHECK(TableDrag({{7}, 7}, 2, 0, false, false, rules).rows == std::set<int>{0, 1, 2});
    CHECK(TableDrag({{3, 7}, 7}, 2, 5, true, false, rules).rows == std::set<int>{2, 5, 7});
    CHECK(TableDrag({{1}, 1}, 2, 3, false, true, rules).rows == std::set<int>{1, 2, 3});
    CHECK(TableDrag({}, 2, 5, false, false, {.rowCount = 8}).rows == std::set<int>{2});
}

TEST_CASE("TableView: an anchor that left the selection goes to the nearest row below, else above") {
    CHECK(TableAnchored({{2, 5}, 3}).anchor == 5);
    CHECK(TableAnchored({{2, 4}, 6}).anchor == 4);
    CHECK(TableAnchored({{2, 4}, 2}).anchor == 2);
}

TEST_CASE("TableView: a click on a header sorts by it first, and a second one turns it around") {
    std::vector<TableSort> sort = TableSortClick({}, "name");
    CHECK(sort == std::vector<TableSort>{{"name", true}});
    sort = TableSortClick(sort, "name");
    CHECK(sort == std::vector<TableSort>{{"name", false}});
    sort = TableSortClick(sort, "size");
    CHECK(sort == std::vector<TableSort>{{"size", true}, {"name", false}});
    CHECK(TableSortClick(sort, "name") == std::vector<TableSort>{{"name", false}, {"size", true}});
}

TEST_CASE("TableView: the last column takes the room, and a column grows no further than it gives way") {
    const TableMetrics m = TableMetricsFor(3, true);
    std::vector<TableColumn> columns = {{"Name", 100.0}, {"Size", 80.0, {}, 30.0}};
    const auto places = PlaceTableColumns(columns, m, 300.0);
    CHECK(places[0].x == 10.0);
    CHECK(places[1].x == 127.0);
    CHECK(places[1].width == 163.0);
    CHECK(TableColumnResize(columns, places, 0, 150.0) == 150.0);
    CHECK(TableColumnResize(columns, places, 0, 500.0) == 233.0);
    CHECK(TableColumnResize(columns, places, 0, -5.0) == 10.0);
    CHECK(TableResizeColumnAt(columns, places, 124.0) == std::size_t{0});
    CHECK_FALSE(TableResizeColumnAt(columns, places, 129.0));
    CHECK_FALSE(TableResizeColumnAt(columns, places, 290.0));
    columns[0].minWidth = columns[0].maxWidth = 100.0;
    CHECK_FALSE(TableResizeColumnAt(columns, places, 126.0));
}

namespace {

using Ids = std::set<std::string>;

struct Files {
    Runtime::Shared<std::vector<std::string>> names{};
    Runtime::Shared<std::set<std::string>> chosen{};
    std::shared_ptr<std::vector<std::string>> opened = std::make_shared<std::vector<std::string>>();
    std::shared_ptr<int> described = std::make_shared<int>(0);
    Runtime::Shared<std::vector<TableSort>> sort{};
    bool enabled = true;
    Runtime::Element body() {
        std::vector<TableRow> rows;
        for (const std::string& name : *names) rows.push_back({.cells = {name, "1 KB"}, .id = name});
        TableOptions options{.selection = Runtime::Binding<Ids>(chosen), .activate = [opened = opened](const std::string& id) { opened->push_back(id); }, .sort = Runtime::Binding<std::vector<TableSort>>(sort)};
        options.cell = [described = described](const TableCell& cell) -> std::optional<Runtime::Element> {
            *described += cell.column == 0;
            return std::nullopt;
        };
        return Runtime::Element(Table({{"Name", 100.0, "name"}, {"Size", 80.0}}, std::move(rows), std::move(options))).Environment<IsEnabledKey>(bool{enabled});
    }
};

// The table in a window 300 by 153: the header, then room for five rows less a point under the top padding.
struct Opened {
    explicit Opened(const Files& files) : graph{Runtime::Element(files).Environment<ReduceMotionKey>(true)} { Frame(); }
    void Frame() {
        graph.Update(), graph.Layout({300.0, 153.0});
        router.SetList(graph.Draw(), {0.0, 0.0});
    }
    void Send(Runtime::PointerPhase phase, Point at, int clicks = 1, Runtime::KeyModifiers modifiers = {}) { router.Pointer(phase, at, clicks, modifiers), Frame(); }
    void Click(Point at, int clicks = 1, Runtime::KeyModifiers modifiers = {}) { Send(Runtime::PointerPhase::Down, at, clicks, modifiers), Send(Runtime::PointerPhase::Up, at, clicks, modifiers); }
    void Key(Runtime::Key key, Runtime::KeyModifiers modifiers = {}) { router.KeyEvent(key, Runtime::KeyPhase::Down, modifiers), Frame(); }
    // The row's top in the window; none for one that is not described.
    std::optional<double> Top(const std::string& id) {
        const auto frames = graph.Frames();
        const auto at = frames.find(id);
        return at == frames.end() ? std::nullopt : std::optional(at->second.y);
    }
    Runtime::Graph graph;
    Runtime::InputRouter router;
};

std::vector<std::string> Letters(int count) {
    std::vector<std::string> names;
    for (int i = 0; i < count; ++i) names.push_back("row" + std::to_string(i));
    return names;
}

} // namespace

TEST_CASE("Table: the selection is the rows', wherever they go") {
    Files files{.names = Runtime::Shared(std::vector<std::string>{"a", "b", "c"})};
    const auto names = files.names;
    const auto chosen = files.chosen;
    Opened window(files);
    window.Click({50.0, 28.0 + 5.0 + 24.0 + 10.0});
    CHECK(*chosen == Ids{"b"});
    names = std::vector<std::string>{"b", "a", "x", "c"};
    window.Frame();
    CHECK(*chosen == Ids{"b"});
    window.Key(Runtime::Key::Down, {.shift = true});
    CHECK(*chosen == Ids{"a", "b"});
    // A row that went leaves the selection with the next change of it.
    names = std::vector<std::string>{"a", "x"};
    window.Frame();
    window.Key(Runtime::Key::Down);
    CHECK(*chosen == Ids{"x"});
}

TEST_CASE("Table: only the rows that show are described, and the arrows bring theirs into view") {
    Files files{.names = Runtime::Shared(Letters(5000))};
    const auto chosen = files.chosen;
    const auto described = files.described;
    Opened window(files);
    CHECK(*described > 0);
    CHECK(*described < 60);
    CHECK(window.Top("row0") == 33.0);
    window.Key(Runtime::Key::Down);   // nothing has the focus yet
    CHECK(chosen.Get().empty());
    window.Click({50.0, 40.0});
    for (int i = 0; i < 6; ++i) window.Key(Runtime::Key::Down);
    CHECK(*chosen == Ids{"row6"});
    CHECK(window.Top("row6") == 153.0 - 24.0);
    window.Key(Runtime::Key::End);
    CHECK(window.Top("row4999") == 153.0 - 10.0 - 24.0);
    CHECK(*chosen == Ids{"row6"});
    window.Key(Runtime::Key::Home);
    CHECK(window.Top("row0") == 33.0);
    window.Key(Runtime::Key::PageDown);   // 125 show: 115 further
    CHECK(window.Top("row5") == 33.0 + 120.0 - 115.0);
    window.Key(Runtime::Key::Up, {.control = true});
    CHECK(*chosen == Ids{"row0"});
    CHECK(window.Top("row0") == 28.0);
    window.Key(Runtime::Key::A, {.control = true});
    CHECK(chosen.Get().size() == 5000);
}

TEST_CASE("Table: a double click opens a row, a drag selects, and a click inside a selection narrows it as it ends") {
    Files files{.names = Runtime::Shared(Letters(5))};
    const auto chosen = files.chosen;
    const auto opened = files.opened;
    Opened window(files);
    const auto row = [](int i) { return Point{50.0, 33.0 + 24.0 * i + 4.0}; };
    window.Click(row(1)), window.Click(row(1), 2);
    CHECK(*opened == std::vector<std::string>{"row1"});
    window.Send(Runtime::PointerPhase::Down, row(0)), window.Send(Runtime::PointerPhase::Move, row(2));
    CHECK(*chosen == Ids{"row0", "row1", "row2"});
    window.Send(Runtime::PointerPhase::Up, row(2));
    window.Send(Runtime::PointerPhase::Down, row(1));
    CHECK(chosen.Get().size() == 3);
    window.Send(Runtime::PointerPhase::Up, row(1));
    CHECK(*chosen == Ids{"row1"});
    CHECK(opened->size() == 1);
}

TEST_CASE("Table: the header sorts and its edges size the columns") {
    Files files{.names = Runtime::Shared(Letters(3))};
    const auto sort = files.sort;
    Opened window(files);
    window.Click({60.0, 14.0});
    CHECK(*sort == std::vector<TableSort>{{"name", true}});
    window.Click({60.0, 14.0}, 1, {.shift = true}), window.Click({200.0, 14.0});   // Shift does not sort, nor a column with no key
    CHECK(*sort == std::vector<TableSort>{{"name", true}});
    window.Send(Runtime::PointerPhase::Down, {60.0, 14.0}), window.Send(Runtime::PointerPhase::Up, {60.0, 60.0});   // let go of outside
    CHECK(*sort == std::vector<TableSort>{{"name", true}});
    CHECK(window.router.Resizes({126.0, 14.0}) == Runtime::ResizeCursor::Both);
    window.Send(Runtime::PointerPhase::Down, {126.0, 14.0}), window.Send(Runtime::PointerPhase::Move, {166.0, 14.0}), window.Send(Runtime::PointerPhase::Up, {166.0, 14.0});
    CHECK(window.router.Resizes({166.0, 14.0}) == Runtime::ResizeCursor::Both);
    CHECK_FALSE(window.router.Resizes({126.0, 14.0}));
    CHECK(*sort == std::vector<TableSort>{{"name", true}});
}

TEST_CASE("Table: in what gives it no height it is as high as its rows") {
    Files files{.names = Runtime::Shared(Letters(40))};
    Runtime::Element page = Runtime::VStack({}, Runtime::Element(files).Id("table"), Runtime::Element(files).Id("other"));
    Runtime::Graph graph{Runtime::Element(ScrollContainer{{}, std::move(page)})};
    graph.Update(), graph.Layout({300.0, 100.0});
    CHECK(graph.Frames().at("table").height == 28.0 + 5.0 + 40 * 24.0 + 10.0);
}

TEST_CASE("Table: a disabled one takes nothing") {
    Files files{.names = Runtime::Shared(Letters(3)), .enabled = false};
    const auto chosen = files.chosen;
    const auto sort = files.sort;
    Opened window(files);
    window.Click({50.0, 40.0}), window.Click({60.0, 14.0}), window.Key(Runtime::Key::Down);
    CHECK(chosen.Get().empty());
    CHECK(sort.Get().empty());
}

namespace {

struct Tree {
    Runtime::Shared<bool> open{};
    Runtime::Shared<Ids> chosen{};
    Runtime::Element body() {
        std::vector<TableRow> rows = {{.cells = {"Folder"}, .expandable = true, .expanded = *open, .id = "folder"}};
        if (*open) rows.push_back({.cells = {"File"}, .level = 1, .id = "file"});
        rows.push_back({.cells = {"Last"}, .id = "last"});
        return Table({TableColumn{}}, std::move(rows), {.selection = Runtime::Binding<Ids>(chosen), .expand = [open = open](const std::string&, bool to) { open = to; }});
    }
};

} // namespace

TEST_CASE("Table: an outline opens by its triangle and the arrows, the selection staying on its row") {
    Tree tree;
    const auto open = tree.open;
    const auto chosen = tree.chosen;
    Runtime::Graph graph{Runtime::Element(tree)};
    Runtime::InputRouter router;
    const auto frame = [&] { graph.Update(), graph.Layout({200.0, 200.0}), router.SetList(graph.Draw(), {}); };
    const auto click = [&](Point at) { router.Pointer(Runtime::PointerPhase::Down, at), router.Pointer(Runtime::PointerPhase::Up, at), frame(); };
    const auto key = [&](Runtime::Key k) { router.KeyEvent(k, Runtime::KeyPhase::Down), frame(); };
    frame();
    click({60.0, 28.0 + 10.0 + 24.0 + 4.0});
    CHECK(*chosen == Ids{"last"});
    click({18.0, 28.0 + 10.0 + 12.0});
    CHECK(*open);
    CHECK(*chosen == Ids{"last"});
    key(Runtime::Key::Up);
    CHECK(*chosen == Ids{"file"});
    key(Runtime::Key::Left);
    CHECK(*chosen == Ids{"folder"});
    key(Runtime::Key::Left);
    CHECK_FALSE(*open);
    key(Runtime::Key::Right);
    CHECK(*open);
}

TEST_CASE("Table: the person's order places the columns it knows among those it does not") {
    const std::vector<TableColumn> columns = {{"Name"}, {"Size"}, {"Kind"}, {"Date"}};
    using Order = std::vector<std::size_t>;
    CHECK(TableColumnOrder(columns, {}, false) == Order{0, 1, 2, 3});
    CHECK(TableColumnOrder(columns, {.order = {"Date", "Name", "Kind", "Size"}}, false) == Order{3, 0, 2, 1});
    CHECK(TableColumnOrder(columns, {.order = {"Kind", "Name", "Gone"}}, false) == Order{2, 1, 0, 3});
    CHECK(TableColumnOrder(columns, {.order = {"Kind", "Name"}, .hidden = {"Size"}}, false) == Order{2, 0, 3});
    CHECK(TableColumnOrder(columns, {.order = {"Kind", "Name"}, .hidden = {"Size"}}, true) == Order{2, 1, 0, 3});
}

TEST_CASE("Table: a dragged column takes the furthest place whose middle its leading edge passed") {
    const std::vector<TableColumnPlace> places = {{0.0, 100.0}, {100.0, 50.0}, {150.0, 100.0}};
    CHECK(TableColumnTarget(places, 0, 25.0, true) == 0);
    CHECK(TableColumnTarget(places, 0, 26.0, true) == 1);
    CHECK(TableColumnTarget(places, 0, 101.0, true) == 2);
    CHECK(TableColumnTarget(places, 0, 101.0, false) == 0);
    CHECK(TableColumnTarget(places, 2, -26.0, false) == 1);
    CHECK(TableColumnTarget(places, 2, -101.0, false) == 0);
}

namespace {

struct Arranged {
    Runtime::Shared<TableCustomization> customization{};
    Runtime::Shared<Ids> chosen{};
    Runtime::Element body() {
        std::vector<TableRow> rows;
        for (const char* name : {"Apple", "Água", "Banana", "Blueberry", "Bolo"}) rows.push_back({.cells = {name, "1 KB", "Food"}, .id = name});
        return Table({{"Name", 60.0}, {"Size", 60.0}, {"Kind", 60.0}}, std::move(rows), {.selection = Runtime::Binding<Ids>(chosen), .customization = Runtime::Binding<TableCustomization>(customization)});
    }
};

struct ArrangedWindow {
    explicit ArrangedWindow(const Arranged& view) : graph{Runtime::Element(view)} { Frame(); }
    void Frame() { graph.Update(), graph.Layout({300.0, 200.0}), router.SetList(graph.Draw(), {0.0, 0.0}); }
    void Send(Runtime::PointerPhase phase, Point at) { router.Pointer(phase, at, 1, {}), Frame(); }
    void Type(const std::string& text) { router.Text(text), Frame(); }
    Runtime::Graph graph;
    Runtime::InputRouter router;
};

} // namespace

TEST_CASE("Table: a header dragged past the middle of the next one changes places with it") {
    Arranged view;
    const auto customization = view.customization;
    ArrangedWindow window(view);
    // The columns are 77 wide from 10, the last one the rest.
    window.Send(Runtime::PointerPhase::Down, {40.0, 10.0});
    window.Send(Runtime::PointerPhase::Drag, {46.0, 10.0});
    window.Send(Runtime::PointerPhase::Drag, {70.0, 10.0});
    CHECK(customization.Get().order.empty());
    window.Send(Runtime::PointerPhase::Drag, {80.0, 10.0});
    CHECK(customization.Get().order == std::vector<std::string>{"Size", "Name", "Kind"});
    window.Send(Runtime::PointerPhase::Drag, {290.0, 10.0});
    CHECK(customization.Get().order == std::vector<std::string>{"Size", "Kind", "Name"});
    window.Send(Runtime::PointerPhase::Drag, {30.0, 10.0});
    window.Send(Runtime::PointerPhase::Up, {30.0, 10.0});
    CHECK(customization.Get().order == std::vector<std::string>{"Name", "Size", "Kind"});
}

TEST_CASE("Table: what is typed goes to the next row that begins with it, whatever the accents") {
    Arranged view;
    const auto chosen = view.chosen;
    ArrangedWindow window(view);
    window.Send(Runtime::PointerPhase::Down, {40.0, 28.0 + 5.0 + 10.0});
    window.Send(Runtime::PointerPhase::Up, {40.0, 28.0 + 5.0 + 10.0});
    CHECK(*chosen == Ids{"Apple"});
    window.Type("a");
    CHECK(*chosen == Ids{"Água"});
    // The same search: none begins with "ab", and what follows does nothing.
    window.Type("b"), window.Type("o");
    CHECK(*chosen == Ids{"Água"});
    window.router.KeyEvent(Runtime::Key::Escape, Runtime::KeyPhase::Down, {});
    window.Type("b"), window.Type("l");
    CHECK(*chosen == Ids{"Blueberry"});
}
