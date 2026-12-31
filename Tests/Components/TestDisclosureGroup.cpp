// A disclosure group's lines and the split views' sharing (Notes\\AppKit\\DisclosureGroup26B131.md).

#include <Glassier/Components/DisclosureGroup.h>
#include <Glassier/Components/HSplitView.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <map>
#include <string>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

// The leaf that takes the pointer at a point, pressed and let go of.
void Click(Graph& graph, Point at) {
    InputRouter router;
    router.SetList(graph.Draw(), {});
    router.Pointer(PointerPhase::Down, at);
    router.Pointer(PointerPhase::Up, at);
    graph.Update();
}

// A view that takes what it is offered between two lengths across.
Element Pane(std::string id, std::optional<double> least, std::optional<double> most) {
    FlexFrameOptions frame;
    frame.minWidth = least, frame.maxWidth = most;
    return Place(std::move(id), std::nullopt, std::nullopt).Frame(frame);
}

struct Panes {
    std::vector<Element> panes;
    Element body() const { return HSplitView(panes); }
};

void Drag(Graph& graph, double from, double to) {
    InputRouter router;
    router.SetList(graph.Draw(), {});
    router.Pointer(PointerPhase::Down, {from, 10.0});
    router.Pointer(PointerPhase::Drag, {to, 10.0});
    router.Pointer(PointerPhase::Up, {to, 10.0});
    graph.Update();
}

} // namespace

TEST_CASE("Disclosure group: the triangle alone opens it, the content under the row in the middle") {
    Graph graph(DisclosureGroup(Place("label", 60.0, 16.0), Binding<bool>::Constant(false), {}));
    graph.Update();
    CHECK(graph.Layout({200.0, 100.0}).height == 24.0);   // 4 above and below the label
    CHECK(graph.Frames()["label"].x == 17.0);             // after 13 and 4

    struct Page {
        State<bool> open = false;
        Element body() { return VStack({.spacing = 0.0}, DisclosureGroup(Place("label", 60.0, 16.0), open, {Place("inside", 40.0, 30.0)}), Place("after", 200.0, 10.0)); }
    };
    Graph page(Page{});
    page.Update();
    page.Layout({200.0, 200.0});
    CHECK_FALSE(page.Frames().contains("inside"));
    Click(page, {40.0, 12.0});   // the label
    page.Layout({200.0, 200.0});
    CHECK_FALSE(page.Frames().contains("inside"));
    const double before = page.Frames()["after"].y;
    Click(page, {6.0, 12.0});
    page.Layout({200.0, 200.0});
    REQUIRE(page.Frames().contains("inside"));
    CHECK(page.Frames()["inside"].x == 80.0);
    CHECK(page.Frames()["after"].y == before + 30.0);
    CHECK(page.Animating());
}

TEST_CASE("Split views: the panes share the room by their lengths, held at their own bounds, a line of a point between two") {
    Graph graph(Panes{{Pane("a", 50.0, 1000.0), Pane("b", 50.0, 1000.0)}});
    graph.Update();
    graph.Layout({201.0, 40.0});
    CHECK(graph.Frames()["a"].width == 100.0);
    CHECK(graph.Frames()["b"].x == 101.0);
    Drag(graph, 100.5, 140.5);
    graph.Layout({201.0, 40.0});
    CHECK(graph.Frames()["a"].width == 140.0);
    CHECK(graph.Frames()["b"].width == 60.0);
    // Twice the room: twice the lengths.
    graph.Layout({401.0, 40.0});
    CHECK(graph.Frames()["a"].width == doctest::Approx(280.0));
    // No further than the least.
    Drag(graph, 280.5, 395.0);
    graph.Layout({401.0, 40.0});
    CHECK(graph.Frames()["b"].width == 50.0);
}

TEST_CASE("Split views: the pane of the greatest priority takes what the whole gains") {
    Graph graph(Panes{{Pane("a", 50.0, 1000.0), Pane("b", 50.0, 1000.0).LayoutPriority(1.0)}});
    graph.Update();
    graph.Layout({201.0, 40.0});
    Drag(graph, graph.Frames()["b"].x - 0.5, 100.5);
    graph.Layout({201.0, 40.0});
    CHECK(graph.Frames()["a"].width == 100.0);
    graph.Layout({301.0, 40.0});
    CHECK(graph.Frames()["a"].width == 100.0);
    CHECK(graph.Frames()["b"].width == 200.0);
}
