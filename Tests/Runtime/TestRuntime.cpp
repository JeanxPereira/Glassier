// Glassier's declarative Runtime, headless: the node tree, identity, State, Environment, a dirty node re-running only its own
// body, the diff by identity and type, the stacks' layout, the draw list and withAnimation on the explicit host clock.

#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <functional>
#include <limits>
#include <map>
#include <string>
#include <vector>

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

// Hooks the tests use to reach into views: the actions bodies hand out, and how often each body ran.
std::map<std::string, std::function<void()>> g_actions;
std::map<std::string, int> g_runs;

Element Box(std::string kind, double w, double h, std::vector<double> values = {}) {
    return Leaf({std::move(kind), [w, h](const ProposedSize&) { return Size{w, h}; }, std::move(values), nullptr});
}

Element Fill(std::string kind, double h) {
    return Leaf({std::move(kind), [h](const ProposedSize& p) { return Size{p.width.value_or(10.0), h}; }, {}, nullptr});
}

struct Counter {
    std::string name;
    State<int> count = 0;
    Element body() {
        ++g_runs[name];
        g_actions[name] = [this] { count = *count + 1; };
        return Box(name, 10.0 + 10.0 * *count, 10.0);
    }
};

struct Pair {
    State<bool> flip = false;
    Element body() {
        ++g_runs["pair"];
        g_actions["pair"] = [this] { flip = !*flip; };
        if (*flip) return HStack({}, Counter{"b"}, Counter{"a"});
        return HStack({}, Counter{"a"}, Counter{"b"});
    }
};

struct KeyedPair {
    State<bool> flip = false;
    Element body() {
        g_actions["keyed"] = [this] { flip = !*flip; };
        if (*flip) return HStack({}, Element(Counter{"b"}).Id("b"), Element(Counter{"a"}).Id("a"));
        return HStack({}, Element(Counter{"a"}).Id("a"), Element(Counter{"b"}).Id("b"));
    }
};

struct Tint {
    using Value = double;
    static Value DefaultValue() { return 0.25; }
};

struct TintReader {
    Element body() {
        ++g_runs["reader"];
        return Box("tint", 10, 10, {Env<Tint>()});
    }
};

struct TintRoot {
    State<double> tint = 0.5;
    Element body() {
        ++g_runs["root"];
        g_actions["tint"] = [this] { tint = 0.75; };
        return VStack({}, Element(TintReader{}).Environment<Tint>(*tint), TintReader{});
    }
};

struct Mover {
    State<double> width = 20.0;
    Element body() {
        g_actions["grow"] = [this] { width = 60.0; };
        g_actions["shrink"] = [this] { width = 20.0; };
        return HStack({.alignment = VerticalAlignment::Center, .spacing = 0.0}, Box("left", *width, 10, {*width}), Box("right", 10, 10));
    }
};

const DrawItem& Find(const DrawList& list, const std::string& kind) {
    for (const DrawItem& item : list)
        if (item.kind == kind) return item;
    FAIL("no draw item " << kind);
    return list.front();
}

void Reset() {
    g_actions.clear();
    g_runs.clear();
}

} // namespace

TEST_CASE("Runtime: a state write re-runs the body of its own node only") {
    Reset();
    Graph graph(Pair{});
    graph.Update();
    CHECK(g_runs["pair"] == 1);
    CHECK(g_runs["a"] == 1);
    CHECK(g_runs["b"] == 1);
    const std::size_t runs = graph.BodyRuns();

    g_actions["a"]();
    CHECK(graph.NeedsUpdate());
    graph.Update();
    CHECK_FALSE(graph.NeedsUpdate());
    CHECK(g_runs["a"] == 2);
    CHECK(g_runs["b"] == 1);
    CHECK(g_runs["pair"] == 1);
    CHECK(graph.BodyRuns() == runs + 1);

    graph.Layout({200, 100});
    const DrawList list = graph.Draw();
    CHECK(Find(list, "a").frame.width == 20.0);
    CHECK(Find(list, "b").frame.width == 10.0);
}

TEST_CASE("Runtime: identity is the position; a node keeps its state when its position and type stay") {
    Reset();
    Graph graph(Pair{});
    graph.Update();
    g_actions["a"](); // a's count is 1 at position 0
    graph.Update();
    g_actions["pair"](); // now b is at position 0, a at 1: position 0 keeps the count of 1
    graph.Update();
    graph.Layout({200, 100});
    const DrawList list = graph.Draw();
    CHECK(Find(list, "b").frame.width == 20.0);
    CHECK(Find(list, "a").frame.width == 10.0);
}

TEST_CASE("Runtime: an explicit id carries a node's state to its new position") {
    Reset();
    Graph graph(KeyedPair{});
    graph.Update();
    g_actions["a"]();
    graph.Update();
    g_actions["keyed"]();
    graph.Update();
    graph.Layout({200, 100});
    const DrawList list = graph.Draw();
    REQUIRE(list.size() == 2);
    CHECK(list[0].kind == "b");
    CHECK(list[0].frame.width == 10.0);
    CHECK(list[1].kind == "a");
    CHECK(list[1].frame.width == 20.0);
    CHECK(list[1].frame.x == 18.0);
}

TEST_CASE("Runtime: a different type at the same position is a new node") {
    Reset();
    struct Switch {
        State<bool> other = false;
        Element body() {
            g_actions["switch"] = [this] { other = !*other; };
            if (*other) return HStack({}, Box("plain", 5, 5));
            return HStack({}, Counter{"c"});
        }
    };
    Graph graph(Switch{});
    graph.Update();
    g_actions["c"]();
    graph.Update();
    const std::size_t nodes = graph.NodeCount();
    g_actions["switch"]();
    graph.Update();
    g_actions["switch"]();
    graph.Update();
    CHECK(graph.NodeCount() == nodes);
    graph.Layout({100, 100});
    CHECK(Find(graph.Draw(), "c").frame.width == 10.0); // the counter came back new, at 0
}

TEST_CASE("Runtime: the environment descends, and a change re-runs the bodies below it") {
    Reset();
    Graph graph(TintRoot{});
    graph.Update();
    graph.Layout({100, 100});
    DrawList list = graph.Draw();
    REQUIRE(list.size() == 2);
    CHECK(list[0].values[0] == 0.5);
    CHECK(list[1].values[0] == 0.25);
    CHECK(g_runs["reader"] == 2);
    g_actions["tint"]();
    graph.Update();
    graph.Layout({100, 100});
    list = graph.Draw();
    CHECK(list[0].values[0] == 0.75);
    CHECK(list[1].values[0] == 0.25);
}

TEST_CASE("Runtime: the root stack lays out its leaves and the draw list carries their frames") {
    Reset();
    struct Column {
        Element body() { return VStack({.alignment = HorizontalAlignment::Leading, .spacing = {}}, Box("top", 30, 10), Fill("wide", 4)); }
    };
    Graph graph(Column{});
    graph.Update();
    const Size size = graph.Layout({120, 300});
    CHECK(size.width == 120.0);
    CHECK(size.height == 22.0);
    const DrawList list = graph.Draw();
    CHECK(Find(list, "top").frame.y == 0.0);
    CHECK(Find(list, "wide").frame.y == 18.0);
    CHECK(Find(list, "wide").frame.width == 120.0);
}

TEST_CASE("Runtime: layoutPriority reaches the stack") {
    Reset();
    struct Row {
        Element body() { return HStack({.alignment = VerticalAlignment::Center, .spacing = 0.0}, Fill("low", 5), Fill("high", 5).LayoutPriority(1)); }
    };
    Graph graph(Row{});
    graph.Update();
    graph.Layout({100, 5});
    const DrawList list = graph.Draw();
    CHECK(Find(list, "high").frame.width == 100.0);
    CHECK(Find(list, "low").frame.width == 0.0);
}

TEST_CASE("Runtime: a change made inside withAnimation follows the spring on the host clock; one outside jumps") {
    Reset();
    Graph graph(Mover{});
    graph.Update();
    graph.Layout({200, 10});
    CHECK(Find(graph.Draw(), "right").frame.x == 20.0);

    WithAnimation(Animation::Default(), [] { g_actions["grow"](); });
    graph.Update();
    graph.Layout({200, 10});
    CHECK(Find(graph.Draw(), "right").frame.x == 20.0); // no time has passed
    CHECK(graph.Animating());

    AnimatedValue reference(20.0);
    reference.SetTarget(60.0, Animation::Default().Value());
    for (int frame = 0; frame < 10; ++frame) {
        graph.Advance(1.0 / 60.0);
        reference.Advance(1.0 / 60.0);
    }
    const DrawList list = graph.Draw();
    CHECK(Find(list, "right").frame.x == reference.Value());
    CHECK(Find(list, "left").frame.width == reference.Value());
    CHECK(Find(list, "left").values[0] == reference.Value());
    CHECK(reference.Value() > 20.0);
    CHECK(reference.Value() < 60.0);

    for (int frame = 0; frame < 600 && graph.Animating(); ++frame) graph.Advance(1.0 / 60.0);
    CHECK_FALSE(graph.Animating());
    CHECK(Find(graph.Draw(), "right").frame.x == 60.0);

    g_actions["shrink"]();
    graph.Update();
    graph.Layout({200, 10});
    CHECK(Find(graph.Draw(), "right").frame.x == 20.0);
    CHECK_FALSE(graph.Animating());
}

TEST_CASE("Runtime: the graph reports each node's body runs in tree order") {
    Reset();
    Graph graph(Pair{});
    graph.Update();
    std::vector<NodeRecord> nodes = graph.Nodes();
    // Pair, its HStack, then each Counter and its leaf.
    REQUIRE(nodes.size() == 6);
    CHECK(nodes[0].depth == 0);
    CHECK(nodes[0].bodyRuns == 1);
    CHECK(nodes[1].bodyRuns == 0); // a stack has no body
    CHECK(nodes[1].depth == 1);
    CHECK(nodes[2].bodyRuns == 1);
    CHECK(nodes[3].type == "a");   // a leaf is named by its kind
    CHECK(nodes[3].depth == 3);
    const std::uint64_t a = nodes[2].id;

    g_actions["a"]();
    graph.Update();
    nodes = graph.Nodes();
    CHECK(nodes[0].bodyRuns == 1);
    CHECK(nodes[2].id == a);
    CHECK(nodes[2].bodyRuns == 2);
    CHECK(nodes[4].bodyRuns == 1);
}

namespace {

struct Copied {
    State<int> count = 0;
    Element body() {
        ++g_runs["copied"];
        g_actions["copied"] = [*this] { count += 1; };
        g_actions["bound"] = [b = Binding(count)] { b = *b + 10; };
        return Box("copied", 10.0 + *count, 10.0);
    }
};

struct CopiedHost {
    State<bool> flip = false;
    Element body() {
        g_actions["host"] = [*this] { flip = !*flip; };
        return HStack({}, Copied{}, Box(*flip ? "on" : "off", 1.0, 1.0));
    }
};

} // namespace

TEST_CASE("Runtime: a copy of a view and a Binding write the node's state, even after the node's view value is replaced") {
    Reset();
    Graph graph(CopiedHost{});
    graph.Update();
    auto stale = g_actions["copied"];
    g_actions["host"](); // the host re-describes: the child's view value is made again
    graph.Update();
    stale();
    CHECK(graph.NeedsUpdate());
    graph.Update();
    g_actions["bound"]();
    graph.Update();
    graph.Layout({200, 100});
    CHECK(Find(graph.Draw(), "copied").frame.width == 21.0);
}

namespace {

// A line of text: its first baseline and its first line's centre stated.
Element Line(std::string kind, double w, double h, double center) {
    LeafOptions leaf;
    leaf.kind = std::move(kind);
    leaf.sizing = [w, h](const ProposedSize&) { return Size{w, h}; };
    leaf.explicitAlignment = [center](AlignmentKey key, Size) -> std::optional<double> {
        return key == AlignmentKey::Vertical(VerticalAlignment::FirstTextLineCenter) ? std::optional(center) : std::nullopt;
    };
    return Leaf(std::move(leaf));
}

} // namespace

TEST_CASE("An overlay on the first text line's centre finds it through the padding, the frame and the stack around the lines") {
    const Alignment first{HorizontalAlignment::Trailing, VerticalAlignment::FirstTextLineCenter};
    Graph graph(VStack(HorizontalAlignment::Leading, 0.0, Box("icon", 5.0, 10.0), Line("title", 40.0, 32.0, 8.0), Line("body", 60.0, 16.0, 8.0))
                    .Padding({6.0, 0.0, 0.0, 0.0})
                    .Frame(100.0, std::nullopt, Alignment::Leading())
                    .Overlay(Box("date", 20.0, 4.0), first));
    graph.Update();
    CHECK(graph.Layout({200.0, 200.0}).height == 64.0);
    const Rect date = Find(graph.Draw(), "date").frame;
    CHECK(date.x == 80.0);
    CHECK(date.y == 6.0 + 10.0 + 8.0 - 2.0);   // the title's, the least of the two
}

TEST_CASE("easeInOut moves the layout by its curve and ends on time") {
    g_actions.clear();
    Graph graph(HStack({VerticalAlignment::Center, 0.0}, Counter{"grow"}, Box("right", 10.0, 10.0)));
    graph.Update();
    graph.Layout({200, 10});
    WithAnimation(Animation::EaseInOut(0.4), [] { g_actions["grow"](); });
    graph.Update();
    graph.Layout({200, 10});
    graph.Advance(0.1);
    CHECK(Find(graph.Draw(), "right").frame.x == doctest::Approx(10.0 + 10.0 * EaseInOutFraction(0.1, 0.4)));
    graph.Advance(0.1);
    CHECK(Find(graph.Draw(), "right").frame.x == doctest::Approx(15.0));
    graph.Advance(0.21);
    CHECK(Find(graph.Draw(), "right").frame.x == 20.0);
    CHECK_FALSE(graph.Animating());
}

TEST_CASE("runtime: a view under many modifiers states its guide a few times, not twice as many for each") {
    int asked = 0;
    LeafOptions leaf;
    leaf.sizing = [](const ProposedSize&) { return Size{10.0, 10.0}; };
    leaf.explicitAlignment = [&asked](AlignmentKey, Size) -> std::optional<double> { return ++asked, std::nullopt; };
    Element element = Leaf(std::move(leaf));
    for (int i = 0; i < 16; ++i) element = std::move(element).Frame(20.0 + i, 20.0 + i);
    Graph graph(std::move(element));
    graph.Update();
    graph.Layout({100.0, 100.0});
    CHECK(asked > 0);
    CHECK(asked < 100);
}

TEST_CASE("A stack of more than 32 children gives the flexible ones what the others leave") {
    std::vector<Element> rows;
    for (int i = 0; i < 40; ++i) rows.push_back(Box("row", 10.0, 5.0));
    rows.insert(rows.begin() + 20, Spacer(0.0));
    rows.push_back(Box("last", 10.0, 5.0));
    Graph graph(VStack({HorizontalAlignment::Center, 0.0}, std::move(rows)));
    graph.Update();
    graph.Layout({10.0, 300.0});
    CHECK(Find(graph.Draw(), "last").frame.y == 295.0);
}

TEST_CASE("Runtime: a view is told that it came, that a value changed and, at the end of its transition, that it went") {
    std::vector<std::string> told;
    struct Shows {
        std::vector<std::string>* told;
        State<int> count = 1;
        Element body() {
            g_actions["set"] = [this] { count = *count + 1; };
            Element box = Box("box", 10.0, 10.0);
            if (*count < 4)
                box = VStack({}, std::move(box), Box("inner", 5.0, 5.0).OnAppear([t = told] { t->push_back("in"); }).OnDisappear([t = told] { t->push_back("out"); }));
            return std::move(box).OnChange(*count, [t = told](int from, int to) { t->push_back(std::to_string(from) + ">" + std::to_string(to)); }, true);
        }
    };
    {
        Graph graph{Element(Shows{&told})};
        const auto pass = [&] { graph.Update(), graph.Layout({100.0, 100.0}); };
        graph.Update();
        CHECK(told.empty());   // nothing while the tree is being described
        graph.Layout({100.0, 100.0});
        CHECK(told == std::vector<std::string>{"1>1", "in"});
        told.clear(), pass();
        CHECK(told.empty());
        g_actions["set"](), g_actions["set"](), pass();
        CHECK(told == std::vector<std::string>{"1>3"});
        told.clear();
        WithAnimation(Animation::EaseInOut(0.2), [] { g_actions["set"](); });
        pass();
        CHECK(told == std::vector<std::string>{"3>4"});   // it fades, still there
        told.clear(), graph.Advance(0.3);
        CHECK(told == std::vector<std::string>{"out"});
        told.clear();
    }
    CHECK(told.empty());
}
