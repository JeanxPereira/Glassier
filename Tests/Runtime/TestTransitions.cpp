// The Runtime's transitions (M4 Stage 3), headless: the transaction and its glass container flags, insertion and removal under a
// transaction with the transition phases reported to a consumer and a removed node kept until its exit transition ends, the
// Namespace and the glass item tags (glassEffectID, glassEffectUnion, glassEffectTransition), and the scheduled start delay.
// Readings: Notes\SwiftUICore\GlassTransitionTiming26B131.md, GlassMatching26B131.md, GlassMaterialize26B131.md,
// GlassUnion26B131.md.

#include <Glassier/Runtime/Transition.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

std::map<std::string, std::function<void()>> g_actions;
std::map<std::string, NamespaceID> g_namespaces;

Element Box(std::string kind, double w, double h) {
    return Leaf({std::move(kind), [w, h](const ProposedSize&) { return Size{w, h}; }, {}, nullptr});
}

std::optional<DrawItem> Find(const DrawList& list, const std::string& kind) {
    for (const DrawItem& item : list)
        if (item.kind == kind) return item;
    return std::nullopt;
}

struct Toggle {
    State<bool> shown = true;
    Element body() {
        g_actions["toggle"] = [this] { shown = !*shown; };
        // Explicit ids: with identity by position c would take b's node (the Runtime has no structural identity for an if).
        std::vector<Element> children{Box("a", 10, 10).Id("a")};
        if (*shown) children.push_back(Box("b", 20, 10).Id("b"));
        children.push_back(Box("c", 10, 10).Id("c"));
        return HStack({.alignment = VerticalAlignment::Center, .spacing = 0.0}, std::move(children));
    }
};

struct Recorder {
    std::vector<TransitionEvent> events;
    std::function<void(const TransitionEvent&)> Sink() {
        return [this](const TransitionEvent& e) { events.push_back(e); };
    }
};

Transaction Animated(const Animation& animation) {
    Transaction t;
    t.animation = animation;
    return t;
}

} // namespace

TEST_CASE("Transitions: a transaction carries its animation, disablesAnimations and the glass container flags, all off by default") {
    const Transaction t;
    CHECK_FALSE(t.animation.Animates());
    CHECK_FALSE(t.disablesAnimations);
    CHECK_FALSE(t.allowGlassContainerMatchingGroups);
    CHECK_FALSE(t.useDefaultGlassContainerAnimation);
    CHECK_FALSE(t.glassContainerSettingsOverride.has_value());
    CHECK_FALSE(t.AnimationIsDefault());

    CHECK(Animated(Animation::Default()).AnimationIsDefault());
    // The default animation's spring, built otherwise, is another animation.
    CHECK_FALSE(Animated(Animation::Spring(0.5, 1.0)).AnimationIsDefault());
    CHECK_FALSE(Animated(Animation::Spring(SpringValue::DurationBounce(0.5, 0.3))).AnimationIsDefault());
}

TEST_CASE("Transitions: withTransaction and withAnimation set the transaction a body's writes are made in") {
    CHECK(Detail::CurrentTransaction() == nullptr);
    Transaction t;
    t.allowGlassContainerMatchingGroups = true;
    t.disablesAnimations = true;
    WithTransaction(t, [] {
        REQUIRE(Detail::CurrentTransaction() != nullptr);
        CHECK(Detail::CurrentTransaction()->allowGlassContainerMatchingGroups);
        CHECK(Detail::CurrentTransaction()->disablesAnimations);
        WithAnimation(Animation::Default(), [] {
            REQUIRE(Detail::CurrentTransaction() != nullptr);
            CHECK(Detail::CurrentTransaction()->AnimationIsDefault());
        });
        CHECK_FALSE(Detail::CurrentTransaction()->animation.Animates());
    });
    CHECK(Detail::CurrentTransaction() == nullptr);
}

TEST_CASE("Transitions: a removal under an animation keeps the node until its exit transition ends, then drops it") {
    g_actions.clear();
    Recorder recorder;
    Graph graph(Toggle{});
    graph.SetTransitionConsumer(recorder.Sink());
    graph.Update();
    graph.Layout({200, 10});
    CHECK(recorder.events.empty()); // the first build is no insertion
    const std::size_t nodes = graph.NodeCount();
    std::optional<DrawItem> b = Find(graph.Draw(), "b");
    REQUIRE(b != std::nullopt);
    const std::uint64_t bNode = b->node;
    CHECK(b->phase == TransitionPhase::Identity);

    WithAnimation(Animation::Default(), [] { g_actions["toggle"](); });
    graph.Update();
    graph.Layout({200, 10});
    REQUIRE(recorder.events.size() == 1);
    CHECK(recorder.events[0].kind == TransitionEvent::Kind::Phase);
    CHECK(recorder.events[0].node == bNode);
    CHECK(recorder.events[0].phase == TransitionPhase::DidDisappear);
    CHECK(recorder.events[0].transaction.AnimationIsDefault());

    DrawList list = graph.Draw();
    b = Find(list, "b");
    REQUIRE(b != std::nullopt); // kept alive
    CHECK(b->leaving);
    CHECK(b->phase == TransitionPhase::DidDisappear);
    CHECK(b->phaseValue == 0.0);
    CHECK(b->frame.x == 10.0);                     // its last frame
    CHECK(Find(list, "c")->frame.x == 30.0);       // the others move with the animation, from where they were
    CHECK(graph.NodeCount() == nodes);             // still counted

    // The phase value follows the transaction's spring from 0 to 1; the node goes when it settles.
    Spring reference(Animation::Default().Parameters(), 0.0);
    reference.SetTarget(1.0);
    int frames = 0;
    while (Find(graph.Draw(), "b") != std::nullopt && frames < 600) {
        graph.Advance(1.0 / 60.0);
        reference.Advance(1.0 / 60.0);
        ++frames;
        if (const auto leaving = Find(graph.Draw(), "b")) CHECK(leaving->phaseValue == reference.Value());
    }
    CHECK(reference.Settled());
    CHECK(frames > 1);
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[1].kind == TransitionEvent::Kind::Dropped);
    CHECK(recorder.events[1].node == bNode);
    CHECK(graph.NodeCount() == nodes - 1);
}

TEST_CASE("Transitions: an insertion under an animation starts at willAppear and moves to identity") {
    g_actions.clear();
    Recorder recorder;
    Graph graph(Toggle{});
    graph.SetTransitionConsumer(recorder.Sink());
    graph.Update();
    g_actions["toggle"](); // removed with no animation: dropped at once
    graph.Update();
    graph.Layout({200, 10});
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[0].phase == TransitionPhase::DidDisappear);
    CHECK(recorder.events[1].kind == TransitionEvent::Kind::Dropped);
    CHECK(Find(graph.Draw(), "b") == std::nullopt);
    recorder.events.clear();

    WithAnimation(Animation::Spring(0.3, 0.8), [] { g_actions["toggle"](); });
    graph.Update();
    graph.Layout({200, 10});
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[0].phase == TransitionPhase::WillAppear);
    CHECK(recorder.events[1].phase == TransitionPhase::Identity);
    CHECK(recorder.events[0].node == recorder.events[1].node);
    CHECK(recorder.events[1].transaction.animation.Parameters().response == 0.3);
    std::optional<DrawItem> b = Find(graph.Draw(), "b");
    REQUIRE(b != std::nullopt);
    CHECK_FALSE(b->leaving);
    CHECK(b->phase == TransitionPhase::Identity);
    CHECK(b->phaseValue == -1.0);
    AnimatedValue reference(-1.0);
    reference.SetTarget(0.0, ValueAnimation::Spring(0.3, 0.8));
    for (int frame = 0; frame < 5; ++frame) {
        graph.Advance(1.0 / 60.0);
        reference.Advance(1.0 / 60.0);
    }
    CHECK(Find(graph.Draw(), "b")->phaseValue == reference.Value());
    for (int frame = 0; frame < 600 && graph.Animating(); ++frame) graph.Advance(1.0 / 60.0);
    CHECK(Find(graph.Draw(), "b")->phaseValue == 0.0);
    recorder.events.clear();

    // With no animation an insertion is at identity at once.
    g_actions["toggle"]();
    graph.Update();
    g_actions["toggle"]();
    graph.Update();
    REQUIRE(recorder.events.size() == 3);
    CHECK(recorder.events[2].phase == TransitionPhase::Identity);
    graph.Layout({200, 10});
    CHECK(Find(graph.Draw(), "b")->phaseValue == 0.0);
}

TEST_CASE("Transitions: a node inserted with its subtree reports once; its leaves take its phase") {
    g_actions.clear();
    struct Inner {
        Element body() { return VStack({}, Box("x", 5, 5), Box("y", 5, 5)); }
    };
    struct Outer {
        State<bool> shown = false;
        Element body() {
            g_actions["outer"] = [this] { shown = !*shown; };
            if (*shown) return HStack({}, Box("a", 5, 5), Inner{});
            return HStack({}, Box("a", 5, 5));
        }
    };
    Recorder recorder;
    Graph graph(Outer{});
    graph.SetTransitionConsumer(recorder.Sink());
    graph.Update();
    WithAnimation(Animation::Default(), [] { g_actions["outer"](); });
    graph.Update();
    graph.Layout({100, 100});
    REQUIRE(recorder.events.size() == 2);
    const DrawList list = graph.Draw();
    CHECK(Find(list, "x")->phaseValue == -1.0);
    CHECK(Find(list, "y")->phaseValue == -1.0);
    CHECK(Find(list, "a")->phaseValue == 0.0);
}

TEST_CASE("Transitions: a Namespace is one id per view, stable across descriptions") {
    g_actions.clear();
    g_namespaces.clear();
    struct Spaced {
        explicit Spaced(std::string n) : name(std::move(n)) {}
        std::string name;
        Namespace ns;
        State<int> n = 0;
        Element body() {
            g_namespaces[name] = ns.ID();
            g_actions[name] = [this] { n = *n + 1; };
            return Box(name, 5, 5);
        }
    };
    struct Two {
        Element body() { return HStack({}, Spaced{"p"}, Spaced{"q"}); }
    };
    Graph graph(Two{});
    graph.Update();
    const NamespaceID p = g_namespaces["p"];
    const NamespaceID q = g_namespaces["q"];
    CHECK_FALSE(p == q);
    g_actions["p"]();
    graph.Update();
    CHECK(g_namespaces["p"] == p);
}

TEST_CASE("Transitions: glassEffectID, glassEffectUnion and glassEffectTransition tag the items below them") {
    CHECK(GlassEffectTransition::MatchedGeometry().tag == 0x41);
    CHECK(GlassEffectTransition::Identity().tag == 0x80);
    CHECK(GlassEffectTransition::Materialize().tag == 0x00);
    CHECK(GlassEffectTransition::Materialize().word0 == 0);
    CHECK(GlassEffectTransition::Materialize(GlassContentEffect::Disabled).word0 == 1);
    CHECK_FALSE(GlassEffectTransition::Materialize() == GlassEffectTransition::Materialize(GlassContentEffect::Disabled));

    g_namespaces.clear();
    struct Tagged {
        Namespace ns;
        Element body() {
            g_namespaces["tagged"] = ns.ID();
            return HStack({}, Box("plain", 5, 5),
                          Element(VStack({}, Box("one", 5, 5), Box("two", 5, 5)))
                              .GlassEffectUnion("pair", ns.ID())
                              .GlassEffectTransition(GlassEffectTransition::Identity()),
                          Box("pill", 5, 5).GlassEffectID("pill", ns.ID()));
        }
    };
    Graph graph(Tagged{});
    graph.Update();
    graph.Layout({100, 100});
    const DrawList list = graph.Draw();
    const NamespaceID ns = g_namespaces["tagged"];
    CHECK_FALSE(Find(list, "plain")->glass.id.has_value());
    CHECK_FALSE(Find(list, "plain")->glass.unionId.has_value());
    CHECK_FALSE(Find(list, "plain")->glass.transition.has_value());
    for (const char* name : {"one", "two"}) {
        const GlassItemTags tags = Find(list, name)->glass;
        REQUIRE(tags.unionId.has_value());
        CHECK(tags.unionId->id == "pair");
        CHECK(tags.unionId->ns == ns);
        REQUIRE(tags.transition.has_value());
        CHECK(*tags.transition == GlassEffectTransition::Identity());
        CHECK_FALSE(tags.id.has_value());
    }
    const GlassItemTags pill = Find(list, "pill")->glass;
    REQUIRE(pill.id.has_value());
    CHECK(pill.id->id == "pill");
    CHECK(pill.id->ns == ns);
}

TEST_CASE("Transitions: an explicit glass id crosses parents: one transaction removes it under one and inserts it under another") {
    g_actions.clear();
    g_namespaces.clear();
    struct Across {
        Namespace ns;
        State<bool> right = false;
        Element body() {
            g_namespaces["across"] = ns.ID();
            g_actions["across"] = [this] { right = !*right; };
            std::vector<Element> left{Box("l", 5, 5)};
            std::vector<Element> rightSide{Box("r", 5, 5)};
            (*right ? rightSide : left).push_back(Box("pill", 30, 10).GlassEffectID("pill", ns.ID()));
            return HStack({}, VStack({}, std::move(left)), VStack({}, std::move(rightSide)));
        }
    };
    Recorder recorder;
    Graph graph(Across{});
    graph.SetTransitionConsumer(recorder.Sink());
    graph.Update();
    graph.Layout({200, 100});
    const std::uint64_t before = Find(graph.Draw(), "pill")->node;

    WithAnimation(Animation::Default(), [] { g_actions["across"](); });
    graph.Update();
    graph.Layout({200, 100});
    REQUIRE(recorder.events.size() == 3);
    const NamespaceID ns = g_namespaces["across"];
    int removed = 0, inserted = 0;
    for (const TransitionEvent& e : recorder.events) {
        REQUIRE(e.glass.id.has_value());
        CHECK(e.glass.id->id == "pill");
        CHECK(e.glass.id->ns == ns);
        CHECK(e.transaction.AnimationIsDefault());
        if (e.phase == TransitionPhase::DidDisappear) {
            CHECK(e.node == before);
            ++removed;
        }
        if (e.phase == TransitionPhase::WillAppear) {
            CHECK(e.node != before);
            ++inserted;
        }
    }
    CHECK(removed == 1);
    CHECK(inserted == 1);
    int pills = 0;
    for (const DrawItem& item : graph.Draw())
        if (item.kind == "pill") ++pills;
    CHECK(pills == 2); // the leaving one and the new one, until the exit ends
}

TEST_CASE("Transitions: a matched entry's start delay is 0.1 + min(0.2, |minOffset| / |container size| * 0.4)") {
    const GlassContainerTransitionSettings s = GlassContainerTransitionSettings::Default();
    CHECK(GlassMatchedEntryStartDelay({0.0, 0.0}, {300.0, 400.0}, s) == 0.1);
    const double t = (std::sqrt(30.0 * 30.0 + 40.0 * 40.0) / std::sqrt(300.0 * 300.0 + 400.0 * 400.0)) * 0.4;
    CHECK(Bits(GlassMatchedEntryStartDelay({30.0, 40.0}, {300.0, 400.0}, s)) == Bits(0.1 + t));
    CHECK(Bits(GlassMatchedEntryStartDelay({-300.0, 400.0}, {300.0, 400.0}, s)) == Bits(0.1 + 0.2));
    CHECK(Bits(GlassMatchedEntryStartDelay({250.0, 0.0}, {300.0, 400.0}, s)) == Bits(0.1 + 0.2)); // 0.2 exactly is the limit
}

TEST_CASE("Transitions: a scheduled run fires at host time + delay with Animation.default") {
    g_actions.clear();
    Recorder recorder;
    Graph graph(Toggle{});
    graph.SetTransitionConsumer(recorder.Sink());
    graph.Update();
    g_actions["toggle"]();
    graph.Update();
    recorder.events.clear();

    graph.Advance(0.25);
    CHECK(graph.Now() == 0.25);
    bool fired = false;
    graph.Schedule(0.5, [&] {
        fired = true;
        g_actions["toggle"]();
    });
    const std::uint64_t cancelled = graph.Schedule(0.25, [] { FAIL("cancelled run fired"); });
    graph.CancelScheduled(cancelled);
    graph.Advance(0.25);
    CHECK_FALSE(fired);
    graph.Advance(0.25);
    CHECK(fired);
    CHECK(graph.NeedsUpdate());
    graph.Update();
    REQUIRE(recorder.events.size() == 2);
    CHECK(recorder.events[0].phase == TransitionPhase::WillAppear);
    CHECK(recorder.events[0].transaction.AnimationIsDefault());
    CHECK(Detail::CurrentTransaction() == nullptr);
}

namespace {

// One box of 40 by 20 beside another, with a transition, brought in and out by "toggle".
struct Coming {
    Runtime::Transition transition;
    State<bool> shown = false;
    Element body() {
        g_actions["toggle"] = [this] { shown = !*shown; };
        std::vector<Element> children{Box("a", 10, 20).Id("a")};
        if (*shown) children.push_back(Box("b", 40, 20).Transition(transition).Padding(0.0).Id("b"));
        return HStack({.alignment = VerticalAlignment::Center, .spacing = 0.0}, std::move(children));
    }
};

void Toggled(Graph& graph, const Animation& animation = Animation::EaseInOut(1.0)) {
    WithAnimation(animation, [] { g_actions["toggle"](); });
    graph.Update();
    graph.Layout({200, 20});
}

DrawItem Shown(Graph& graph) {
    const std::optional<DrawItem> b = Find(graph.Draw(), "b");
    REQUIRE(b != std::nullopt);
    return *b;
}

} // namespace

TEST_CASE("Transitions: a view that names one comes and goes by it, whatever modifiers are around it") {
    const auto graphOf = [](Runtime::Transition transition) {
        g_actions.clear();
        auto graph = std::make_unique<Graph>(Coming{std::move(transition)});
        graph->Update();
        graph->Layout({200, 20});
        Toggled(*graph);
        return graph;
    };
    SUBCASE("a move, from beyond the edge by the view's own size, and back to the same edge") {
        const auto graph = graphOf(Runtime::Transition::Move(Edge::Bottom));
        CHECK(Shown(*graph).frame.y == 20.0);
        CHECK(ShownOpacity(Shown(*graph)) == 1.0);
        graph->Advance(0.5);
        CHECK(Shown(*graph).frame.y == doctest::Approx(10.0).epsilon(0.001));
        graph->Advance(1.0);
        CHECK(Shown(*graph).frame.y == 0.0);
        Toggled(*graph);
        graph->Advance(0.5);
        CHECK(Shown(*graph).leaving);
        CHECK(Shown(*graph).frame.y == doctest::Approx(10.0).epsilon(0.001));
        graph->Advance(1.0);
        CHECK(Find(graph->Draw(), "b") == std::nullopt);
    }
    SUBCASE("a push: in from one edge, out by the other, with a fade") {
        const auto graph = graphOf(Runtime::Transition::Push(Edge::Trailing));
        CHECK(Shown(*graph).frame.x == 50.0);
        CHECK(ShownOpacity(Shown(*graph)) == 0.0);
        graph->Advance(2.0);
        Toggled(*graph);
        graph->Advance(0.5);
        CHECK(Shown(*graph).frame.x == doctest::Approx(-10.0).epsilon(0.001));
        CHECK(ShownOpacity(Shown(*graph)) == doctest::Approx(0.5).epsilon(0.001));
    }
    SUBCASE("a scale about its anchor") {
        const auto graph = graphOf(Runtime::Transition::Scale(0.5, UnitPoint::TopLeading()));
        const std::optional<DrawTransform> transform = Shown(*graph).transform;
        REQUIRE(transform.has_value());
        CHECK((*transform)({10.0, 0.0}).x == 10.0);
        CHECK((*transform)({50.0, 20.0}).x == 30.0);
        graph->Advance(2.0);
        CHECK_FALSE(Shown(*graph).transform.has_value());
    }
    SUBCASE("opened from the top down") {
        const auto graph = graphOf(Runtime::Transition::VerticalDisclosure());
        graph->Advance(0.5);
        REQUIRE(Shown(*graph).clip.has_value());
        CHECK(Shown(*graph).clip->frame.height == doctest::Approx(10.0).epsilon(0.001));
        CHECK(Shown(*graph).frame.height == 20.0);
        graph->Advance(1.0);
        CHECK_FALSE(Shown(*graph).clip.has_value());
    }
    SUBCASE("out of focus and smaller: what goes away in an upward one grows") {
        const auto graph = graphOf(Runtime::Transition::BlurReplace(true));
        CHECK(ShownOpacity(Shown(*graph)) == 0.0);
        graph->Advance(2.0);
        CHECK(Shown(*graph).within.blur == 0.0);
        Toggled(*graph);
        graph->Advance(0.5);
        CHECK(ShownOpacity(Shown(*graph)) == doctest::Approx(0.5).epsilon(0.001));
        const DrawItem half = Shown(*graph);
        REQUIRE(half.transform.has_value());
        CHECK(half.within.blur == doctest::Approx(3.5).epsilon(0.001));
        CHECK((*half.transform)({1.0, 0.0}).x - (*half.transform)({0.0, 0.0}).x == doctest::Approx(1.05).epsilon(0.001));
    }
    SUBCASE("one for coming and another for going") {
        const auto graph = graphOf(Runtime::Transition::Asymmetric(Runtime::Transition::Offset(6.0, 0.0), Runtime::Transition::Opacity()));
        CHECK(Shown(*graph).frame.x == 16.0);
        CHECK(ShownOpacity(Shown(*graph)) == 1.0);
        graph->Advance(2.0);
        Toggled(*graph);
        graph->Advance(0.5);
        CHECK(Shown(*graph).frame.x == 10.0);
        CHECK(ShownOpacity(Shown(*graph)) == doctest::Approx(0.5).epsilon(0.001));
    }
    SUBCASE("none at all: gone at once") {
        const auto graph = graphOf(Runtime::Transition::Identity());
        CHECK(ShownOpacity(Shown(*graph)) == 1.0);
        Toggled(*graph);
        CHECK(Find(graph->Draw(), "b") == std::nullopt);
    }
    SUBCASE("an animation of its own, where the change has none") {
        const auto graph = graphOf(Runtime::Transition::Opacity().Animated(Animation::EaseInOut(1.0)));
        graph->Advance(2.0);
        Toggled(*graph, Animation::None());
        graph->Advance(0.5);
        CHECK(ShownOpacity(Shown(*graph)) == doctest::Approx(0.5).epsilon(0.001));
        graph->Advance(1.0);
        CHECK(Find(graph->Draw(), "b") == std::nullopt);
    }
}

TEST_CASE("Transitions: a view brought back while it goes is the same one, turned around where it was") {
    g_actions.clear();
    Graph graph(Coming{Runtime::Transition::Move(Edge::Bottom)});
    graph.Update();
    graph.Layout({200, 20});
    Toggled(graph);
    graph.Advance(2.0);
    const std::uint64_t node = Shown(graph).node;
    Toggled(graph);
    graph.Advance(0.5);
    const double there = Shown(graph).frame.y;
    Toggled(graph);
    CHECK(Shown(graph).node == node);
    CHECK_FALSE(Shown(graph).leaving);
    CHECK(Shown(graph).frame.y == doctest::Approx(there));
    graph.Advance(3.0);
    CHECK(Shown(graph).frame.y == 0.0);
}

namespace {

// Two boxes one over the other, the first under an animation(_:value:) that follows `watched`; both go with `width`.
struct Watched {
    Animation animation;
    State<double> width = 10.0;
    State<int> watched = 0;
    Element body() {
        g_actions["both"] = [this] { width = 50.0, watched = *watched + 1; };
        g_actions["width"] = [this] { width = 90.0; };
        return VStack({.alignment = HorizontalAlignment::Leading, .spacing = 0.0}, {Box("own", *width, 10).Animation(animation, *watched), Box("other", *width, 10)});
    }
};

double WidthOf(Graph& graph, const char* kind) { return Find(graph.Draw(), kind)->frame.width; }

void Lay(Graph& graph) { graph.Update(), graph.Layout({200, 100}); }

} // namespace

TEST_CASE("Transitions: animation(_:value:) moves what is below it, only when its value is another") {
    g_actions.clear();
    Graph graph(Watched{Animation::Linear(1.0)});
    Lay(graph);
    g_actions["both"]();
    Lay(graph);
    CHECK(WidthOf(graph, "own") == 10.0);
    CHECK(WidthOf(graph, "other") == 50.0);
    graph.Advance(0.5);
    CHECK(WidthOf(graph, "own") == doctest::Approx(30.0));
    graph.Advance(0.6);
    CHECK(WidthOf(graph, "own") == 50.0);
    g_actions["width"]();
    Lay(graph);
    CHECK(WidthOf(graph, "own") == 90.0);
}

TEST_CASE("Transitions: animation(_:value:) goes over the change's own animation, not over one that disables them") {
    g_actions.clear();
    {
        Graph graph(Watched{Animation::None()});
        Lay(graph);
        WithAnimation(Animation::Linear(1.0), [] { g_actions["both"](); });
        Lay(graph);
        CHECK(WidthOf(graph, "own") == 50.0);
        CHECK(WidthOf(graph, "other") == 10.0);
    }
    Graph graph(Watched{Animation::Linear(1.0)});
    Lay(graph);
    Transaction still;
    still.disablesAnimations = true;
    WithTransaction(still, [] { g_actions["both"](); });
    Lay(graph);
    CHECK(WidthOf(graph, "own") == 50.0);
}

TEST_CASE("Transitions: an inspector takes its width from the view, and slides in and out") {
    g_actions.clear();
    struct Page {
        State<bool> shown = false;
        Element body() {
            g_actions["toggle"] = [this] { shown = !*shown; };
            return Leaf({"page", [](const ProposedSize& p) { return Size{p.width.value_or(0.0), p.height.value_or(0.0)}; }, {}, nullptr}).Inspector(shown, Box("held", 40, 20), 80.0);
        }
    };
    Graph graph(Page{});
    Lay(graph);
    CHECK(WidthOf(graph, "page") == 200.0);
    CHECK_FALSE(Find(graph.Draw(), "held").has_value());
    g_actions["toggle"]();
    Lay(graph);
    CHECK(WidthOf(graph, "page") == 200.0);   // it moves, from where it was
    graph.Advance(1.0);
    CHECK(WidthOf(graph, "page") == 120.0);
    CHECK(Find(graph.Draw(), "held")->frame.x == 140.0);
    CHECK(Find(graph.Draw(), "held")->frame.y == 40.0);
    g_actions["toggle"]();
    Lay(graph);
    CHECK(Find(graph.Draw(), "held").has_value());
    graph.Advance(1.0);
    CHECK(WidthOf(graph, "page") == 200.0);
    CHECK_FALSE(Find(graph.Draw(), "held").has_value());
}
