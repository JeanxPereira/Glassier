// A stack's pages, its links and what it tells the window's toolbar; a group box's places (Notes\SwiftUI\Navigation26B131.md,
// SplitToolbar26B131.md, LabeledSpacing26B131.md).

#include <Glassier/Components/GroupBox.h>
#include <Glassier/Components/NavigationSplitView.h>
#include <Glassier/Components/NavigationStack.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <string>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

std::shared_ptr<const Navigation> g_navigation;
std::map<std::string, State<int>> g_counts;

NavigationPath::Step StepOf(int value) {
    NavigationPath path;
    path.Append(value);
    return path.Steps().back();
}

// A page with a state of its own, which takes the whole stack.
struct Page {
    std::string name;
    State<int> count = 0;
    Element body() {
        g_navigation = Env<NavigationKey>();
        g_counts.erase(name), g_counts.emplace(name, count);
        LeafOptions leaf;
        leaf.kind = name + ":" + std::to_string(*count);
        leaf.sizing = [](const ProposedSize& p) { return Size{p.width.value_or(10.0), p.height.value_or(10.0)}; };
        return Leaf(std::move(leaf)).NavigationTitle(name);
    }
};
struct Pages {
    State<NavigationPath> path = NavigationPath();
    Element body() {
        return NavigationStack{.root = Page{"root"}, .path = path, .destinations = {Destination<int>([](int n) { return Page{"page" + std::to_string(n)}; })}};
    }
};

// What is drawn of the pages, in order.
std::string Drawn(Graph& graph) {
    graph.Update();
    graph.Layout({200.0, 100.0});
    std::string names;
    for (const DrawItem& item : graph.Draw())
        if (item.kind.starts_with("root") || item.kind.starts_with("page")) names += item.kind + " ";
    return names;
}

} // namespace

TEST_CASE("Navigation stack: the last page alone is drawn, and those under it keep their states") {
    Graph graph{Element(Pages{})};
    CHECK(Drawn(graph) == "root:0 ");
    g_counts.at("root") = 3;
    CHECK(Drawn(graph) == "root:3 ");
    g_navigation->push(StepOf(1));
    CHECK(Drawn(graph) == "page1:0 ");
    g_counts.at("page1") = 5;
    g_navigation->push(StepOf(2));
    CHECK(Drawn(graph) == "page2:0 ");
    g_navigation->pop();
    CHECK(Drawn(graph) == "page1:5 ");
    g_navigation->pop();
    CHECK(Drawn(graph) == "root:3 ");
    g_navigation->pop();   // nothing under the root
    CHECK(Drawn(graph) == "root:3 ");
    g_navigation->push(StepOf(1));   // a page that went is another when it comes again
    CHECK(Drawn(graph) == "page1:0 ");
}

TEST_CASE("Navigation stack: a page slides over the other only inside an animation") {
    Graph graph{Element(Pages{})};
    Drawn(graph);
    WithAnimation(Animation::Default(), [] { g_navigation->push(StepOf(1)); });
    Drawn(graph);
    const DrawList list = graph.Draw();
    const auto page = std::ranges::find(list, std::string("page1:0"), &DrawItem::kind);
    REQUIRE(page != list.end());
    CHECK(page->frame.x == doctest::Approx(200.0));   // from the trailing edge
    for (int i = 0; i < 120; ++i) graph.Advance(1.0 / 60.0);
    const DrawList after = graph.Draw();
    CHECK(std::ranges::find(after, std::string("page1:0"), &DrawItem::kind)->frame.x == doctest::Approx(0.0));
}

TEST_CASE("Navigation stack: the window is told the top page's title, and a way back off the root") {
    Graph graph{Element(Pages{})};
    Drawn(graph);
    NavigationBar bar = NavigationBarOf(graph.Draw());
    CHECK(bar.stack);
    CHECK(*bar.title == "root");
    CHECK_FALSE(bar.back);
    g_navigation->push(StepOf(7));
    Drawn(graph);
    bar = NavigationBarOf(graph.Draw());
    CHECK(*bar.title == "page7");
    REQUIRE(bar.back);
    (*bar.back)();
    CHECK(Drawn(graph) == "root:0 ");
}

TEST_CASE("Navigation stack: in a sheet each page is under its title, with a button that goes back off the root") {
    EnvironmentValues environment;
    environment.Set<InSheetKey>(true);
    Pages pages;
    Graph graph(pages, environment);
    const auto opacity = [&] {
        double shown = -1.0;
        for (const DrawItem& item : graph.Draw())
            if (item.kind == GlassButtonKind && !item.leaving) shown = item.opacity;
        return shown;
    };
    const auto top = [&](const std::string& name) {
        for (const DrawItem& item : graph.Draw())
            if (item.kind.starts_with(name)) return item.frame.y;
        return -1.0;
    };
    CHECK(Drawn(graph).contains("root:0"));
    Drawn(graph);   // the title is known after the first layout
    CHECK(opacity() == 0.0);
    CHECK(top("root") > 0.0);
    g_navigation->push(StepOf(1));
    Drawn(graph), Drawn(graph);
    CHECK(opacity() == 1.0);
    CHECK(top("page1") > 0.0);
    g_navigation->pop();
    CHECK(Drawn(graph).contains("root:0"));
    CHECK(opacity() == 0.0);
}

TEST_CASE("Navigation path: a value is the same step where it is equal, a view where it is the same one") {
    CHECK(StepOf(1).Same(StepOf(1)));
    CHECK_FALSE(StepOf(1).Same(StepOf(2)));
    NavigationPath path;
    path.Append(1), path.Append(std::string("a")), path.Append(Element(Spacer()));
    CHECK(path.Count() == 3);
    CHECK_FALSE(path.Steps()[0].Same(path.Steps()[1]));
    CHECK(path.Steps()[2].Same(path.Steps()[2]));
    path.RemoveLast(5);
    CHECK(path.Empty());
}

TEST_CASE("Group box: the label 3 over a plate, 10 in from its edge, the content 5 in from it") {
    Graph graph(GroupBox(Place("label", 30.0, 13.0), {Place("one", 80.0, 20.0)}));
    graph.Update();
    CHECK(graph.Layout({200.0, 200.0}).height == 46.0);
    CHECK(graph.Frames()["label"].x == 10.0);
    CHECK(graph.Frames()["one"] == Rect{5.0, 21.0, 80.0, 20.0});
}

TEST_CASE("Split toolbar: a separator between the list's items and the detail's only where both have some") {
    const auto kinds = [](bool list, bool detail) {
        auto split = std::make_shared<NavigationSplit>();
        for (const SplitBehavior behavior : {SplitBehavior::Sidebar, SplitBehavior::ContentList, SplitBehavior::Plain}) split->panes.push_back({NavigationColumn(behavior), Spacer()});
        const auto items = [] { return std::make_shared<const std::vector<WindowToolbarItem>>(std::vector<WindowToolbarItem>{ToolbarSymbolItem("plus", [] {}, false)}); };
        std::vector<NavigationBar> bars(3);
        if (list) bars[1].items = items();
        if (detail) bars[2].items = items();
        std::size_t separators = 0;
        for (const WindowToolbarItem& item : NavigationSplitToolbarItems(*split, bars, [] {}, {})) separators += item.spec.kind == Window::ToolbarItemSpec::Kind::Tracking;
        return separators;
    };
    CHECK(kinds(true, true) == 1);
    CHECK(kinds(true, false) == 0);
    CHECK(kinds(false, true) == 0);
}
