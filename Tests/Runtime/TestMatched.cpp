#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

// A box as large as it is proposed.
Element Filling(std::string kind) {
    return Leaf({std::move(kind), [](const ProposedSize& p) { return Size{p.width.value_or(10.0), p.height.value_or(10.0)}; }, {}, nullptr});
}
Element Fixed(std::string kind, double w, double h) {
    return Leaf({std::move(kind), [w, h](const ProposedSize&) { return Size{w, h}; }, {}, nullptr});
}
std::optional<Rect> At(const Graph& graph, const std::string& kind) {
    for (const DrawItem& item : graph.Draw())
        if (item.kind == kind) return item.frame;
    return std::nullopt;
}
void Lay(Graph& graph) { graph.Update(), graph.Layout({200, 100}); }

// A small picture at the left that gives way to a large one at the right.
struct Hero {
    std::shared_ptr<std::function<void()>> toggle;
    Namespace space = {};
    State<bool> open = false;
    Element body() {
        *toggle = [this] { open = !*open; };
        Element view = *open ? Filling("large").MatchedGeometryEffect("picture", space).Frame(100, 50).Id("large") : Filling("small").MatchedGeometryEffect("picture", space).Frame(20, 10).Id("small");
        return HStack({.alignment = VerticalAlignment::Top, .spacing = 0.0}, {Fixed("lead", *open ? 100 : 0, 10), std::move(view)}).Frame({.width = 200, .height = 100, .alignment = Alignment::TopLeading()});
    }
};

// A mark that is under the tab chosen, whose own place is the row's middle.
struct Tabs {
    std::shared_ptr<std::function<void(int)>> choose;
    MatchedGeometryOptions mark = {};
    Namespace space = {};
    State<int> chosen = 0;
    Element body() {
        *choose = [this](int i) { chosen = i; };
        mark.isSource = false;
        return HStack({.spacing = 0.0}, {Fixed("one", 40, 10).MatchedGeometryEffect("0", space).Id("one"), Fixed("two", 60, 20).MatchedGeometryEffect("1", space).Id("two")})
            .Background(Filling("mark").MatchedGeometryEffect(std::to_string(*chosen), space, mark).Frame(10, 10))
            .Frame({.width = 200, .height = 100, .alignment = Alignment::TopLeading()});
    }
};

void CheckRect(const std::optional<Rect>& r, double x, double y, double w, double h) {
    REQUIRE(r);
    CHECK(r->x == doctest::Approx(x));
    CHECK(r->y == doctest::Approx(y));
    CHECK(r->width == doctest::Approx(w));
    CHECK(r->height == doctest::Approx(h));
}

} // namespace

TEST_CASE("Matched geometry: what comes starts from where what goes is, and both arrive together") {
    const auto toggle = std::make_shared<std::function<void()>>();
    Graph graph(Hero{toggle});
    Lay(graph);
    CheckRect(At(graph, "small"), 0, 0, 20, 10);
    WithAnimation(Animation::Linear(1.0), [&] { (*toggle)(); });
    Lay(graph);
    CheckRect(At(graph, "large"), 0, 0, 20, 10);
    CheckRect(At(graph, "small"), 0, 0, 20, 10);
    graph.Advance(0.5);
    CheckRect(At(graph, "large"), 50, 0, 60, 30);
    CheckRect(At(graph, "small"), 50, 0, 60, 30);
    // Turned back on the way, from where they are.
    WithAnimation(Animation::Linear(1.0), [&] { (*toggle)(); });
    Lay(graph);
    CheckRect(At(graph, "small"), 50, 0, 60, 30);
    graph.Advance(3.0), graph.Advance(0.0);
    CheckRect(At(graph, "small"), 0, 0, 20, 10);
    CHECK_FALSE(At(graph, "large"));
}

TEST_CASE("Matched geometry: without an animation the one that comes is at its place at once") {
    const auto toggle = std::make_shared<std::function<void()>>();
    Graph graph(Hero{toggle});
    Lay(graph);
    (*toggle)();
    Lay(graph);
    CheckRect(At(graph, "large"), 100, 0, 100, 50);
    CHECK_FALSE(At(graph, "small"));
}

TEST_CASE("Matched geometry: a view that is no source is where its source is, and keeps its own room") {
    const auto choose = std::make_shared<std::function<void(int)>>();
    Graph graph(Tabs{choose});
    Lay(graph);
    CheckRect(At(graph, "mark"), 0, 5, 40, 10);
    CheckRect(At(graph, "two"), 40, 0, 60, 20);
    WithAnimation(Animation::Linear(1.0), [&] { (*choose)(1); });
    Lay(graph);
    graph.Advance(0.5);
    CheckRect(At(graph, "mark"), 20, 2.5, 50, 15);
    graph.Advance(1.0);
    CheckRect(At(graph, "mark"), 40, 0, 60, 20);
}

TEST_CASE("Matched geometry: only the place, or only the size, and the anchor they are brought together at") {
    const auto choose = std::make_shared<std::function<void(int)>>();
    {
        Graph graph(Tabs{choose, {.properties = MatchedGeometryProperties::Position}});
        Lay(graph);
        CheckRect(At(graph, "mark"), 15, 5, 10, 10);
    }
    {
        Graph graph(Tabs{choose, {.properties = MatchedGeometryProperties::Position, .anchor = UnitPoint::TopLeading()}});
        Lay(graph);
        CheckRect(At(graph, "mark"), 20, 10, 10, 10);   // its corner at the source's middle, the source's own anchor
    }
    {
        Graph graph(Tabs{choose, {.properties = MatchedGeometryProperties::Size}});
        Lay(graph);
        CheckRect(At(graph, "mark"), 45, 5, 40, 10);
    }
}
