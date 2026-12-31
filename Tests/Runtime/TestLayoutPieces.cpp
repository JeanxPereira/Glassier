// aspectRatio, ViewThatFits, GeometryReader, preferences and right to left, as Glassier ports them (Runtime/Layout.h, Runtime/View.h). The
// expectations are worked out by hand from the readings in Glassier-Evidence, Notes\SwiftUICore\LayoutPieces26B131.md.

#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

Element Fixed(std::string id, double w, double h) {
    LeafOptions o;
    o.kind = id;
    o.sizing = [w, h](const ProposedSize&) { return Size{w, h}; };
    return Leaf(std::move(o)).Id(std::move(id));
}

// Takes what it is proposed, `w` by `h` when it is not.
Element Flexible(std::string id, double w, double h) {
    LeafOptions o;
    o.kind = id;
    o.sizing = [w, h](const ProposedSize& p) { return Size{p.width.value_or(w), p.height.value_or(h)}; };
    return Leaf(std::move(o)).Id(std::move(id));
}

void CheckRect(const Rect& r, double x, double y, double w, double h) {
    CHECK(r.x == doctest::Approx(x));
    CHECK(r.y == doctest::Approx(y));
    CHECK(r.width == doctest::Approx(w));
    CHECK(r.height == doctest::Approx(h));
}

std::map<std::string, Rect> Frames(Element root, Size size) {
    Graph graph(std::move(root));
    graph.Update();
    graph.Layout(size);
    return graph.Frames();
}

struct Widest {
    using Value = double;
    static double DefaultValue() { return -1.0; }
    static void Reduce(double& value, double next) { value = std::max(value, next); }
};

} // namespace

TEST_CASE("Layout: an aspect ratio fits inside its room, or fills it") {
    CheckRect(Frames(Flexible("a", 1, 1).AspectRatio(2.0, ContentMode::Fit).Frame(100.0, 100.0), {100, 100})["a"], 0, 25, 100, 50);
    CheckRect(Frames(Flexible("a", 1, 1).AspectRatio(2.0, ContentMode::Fill).Frame(100.0, 100.0), {100, 100})["a"], -50, 0, 200, 100);
    // Without a ratio, the ideal size's: 30 by 10 in 60 by 60.
    CheckRect(Frames(Flexible("a", 30, 10).ScaledToFit().Frame(60.0, 60.0), {60, 60})["a"], 0, 20, 60, 20);
    // One side proposed decides alone.
    CheckRect(Frames(Flexible("a", 30, 10).ScaledToFill().Frame(60.0, std::nullopt).FixedSize(false, true), {60, 500})["a"], 0, 0, 60, 20);
}

TEST_CASE("Layout: ViewThatFits takes the first child within the room, the last when none is") {
    const auto choose = [](double width, ViewThatFitsOptions options = {}) {
        Graph graph(ViewThatFits(options, {Fixed("wide", 100, 10), Fixed("middle", 60, 10), Fixed("narrow", 30, 40)}));
        graph.Update();
        graph.Layout({width, 20});
        const DrawList list = graph.Draw();
        REQUIRE(list.size() == 1);
        return list.front().kind;
    };
    CHECK(choose(100) == "wide");
    CHECK(choose(99) == "middle");
    CHECK(choose(10) == "narrow");
    CHECK(choose(10, {.horizontal = false, .vertical = true}) == "wide");
}

TEST_CASE("Layout: a choice that comes back begins where it is put") {
    Graph graph(ViewThatFits({}, {Fixed("wide", 100, 10), Fixed("narrow", 30, 10)}));
    graph.Update();
    graph.Layout({120, 20});
    graph.Layout({50, 20});
    CHECK(graph.Frames().count("wide") == 0);
    graph.Layout({120, 20});
    CHECK(graph.Draw().front().kind == "wide");
    CHECK_FALSE(graph.Animating());
}

TEST_CASE("Layout: a GeometryReader takes its room and describes its content for it") {
    int described = 0;
    Graph graph(HStack(VerticalAlignment::Top, 0.0, Fixed("a", 20, 10), GeometryReader([&](const GeometryProxy& proxy) {
                           ++described;
                           return Fixed("half", proxy.GetSize().width / 2.0, proxy.GetSize().height);
                       }).Id("reader")));
    graph.Update();
    graph.Layout({100, 40});
    CheckRect(graph.Frames()["reader"], 20, 0, 80, 40);
    CheckRect(graph.Frames()["half"], 20, 0, 40, 40);
    graph.Layout({100, 40});
    CHECK(described == 1);
    graph.Layout({60, 40});
    CheckRect(graph.Frames()["half"], 20, 0, 20, 40);
    CHECK(described == 2);
}

TEST_CASE("Runtime: preferences are reduced in order, replaced by a writer above and changed by a transform") {
    std::vector<double> told;
    const auto observe = [&](Element e) {
        Graph graph(std::move(e).OnPreferenceChange<Widest>([&](const double& v) { told.push_back(v); }));
        graph.Update();
        graph.Layout({100, 100});
        graph.Layout({90, 100});   // the same value is not told again
    };
    observe(HStack({}, Fixed("a", 1, 1).Preference<Widest>(3.0), Fixed("b", 1, 1), Fixed("c", 1, 1).Preference<Widest>(7.0)));
    observe(HStack({}, Fixed("a", 1, 1).Preference<Widest>(3.0)).Preference<Widest>(1.0));
    observe(Fixed("a", 1, 1).Preference<Widest>(3.0).TransformPreference<Widest>([](double& v) { v *= 2.0; }));
    observe(Fixed("a", 1, 1));
    CHECK(told == std::vector<double>{7.0, 1.0, 6.0, -1.0});
}

TEST_CASE("Runtime: a child's size goes up through a reader and a preference") {
    double width = 0.0;
    Graph graph(Fixed("a", 42, 10)
                    .Background(GeometryReader([](const GeometryProxy& p) { return Fixed("probe", 0, 0).Preference<Widest>(p.GetSize().width); }))
                    .OnPreferenceChange<Widest>([&](const double& v) { width = v; }));
    graph.Update();
    graph.Layout({100, 100});
    CHECK(width == 42.0);
}

TEST_CASE("Layout: right to left mirrors every layout in its bounds") {
    const auto frames = Frames(HStack(VerticalAlignment::Top, 5.0, Fixed("a", 20, 10), Fixed("b", 30, 10))
                                   .Padding({0.0, 7.0, 0.0, 0.0})
                                   .Frame(100.0, 10.0, Alignment::Leading())
                                   .Environment<LayoutDirectionKey>(LayoutDirection::RightToLeft),
                               {100, 10});
    // Left to right: a at 7, b at 32.
    CheckRect(frames.at("a"), 73, 0, 20, 10);
    CheckRect(frames.at("b"), 38, 0, 30, 10);
}
