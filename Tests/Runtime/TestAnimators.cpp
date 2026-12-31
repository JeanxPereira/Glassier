#include <Glassier/Runtime/Animators.h>

#include <doctest/doctest.h>

#include <functional>
#include <map>
#include <string>

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

std::map<std::string, std::function<void()>> g_do;

Element Box(double width) {
    return Leaf({"box", [width](const ProposedSize&) { return Size{width, 10.0}; }, {}, nullptr});
}

double Width(Graph& graph) {
    for (const DrawItem& item : graph.Draw())
        if (item.kind == "box") return item.frame.width;
    return -1.0;
}

void Lay(Graph& graph) { graph.Update(), graph.Layout({500, 100}); }

// One turn of the host: the clock, then what was written.
void Turn(Graph& graph, double seconds) { graph.Advance(seconds), Lay(graph); }

struct Phases {
    bool triggered = false;
    Runtime::Animation animation = Runtime::Animation::Linear(1.0);
    State<int> trigger = 0;
    Element body() {
        g_do["trigger"] = [this] { trigger = *trigger + 1; };
        const auto content = [](double width) { return Box(width); };
        const auto how = [animation = animation](double) { return animation; };
        const std::vector<double> phases{10.0, 20.0, 30.0};
        return triggered ? PhaseAnimator(phases, *trigger, content, how) : PhaseAnimator(phases, content, how);
    }
};

} // namespace

TEST_CASE("PhaseAnimator: without a trigger the phases go round from the first frame, each for its animation's time") {
    Graph graph(Phases{});
    Lay(graph);
    CHECK(Width(graph) == 10.0);
    CHECK(graph.Animating());
    Turn(graph, 0.01);   // to the second
    CHECK(Width(graph) == 10.0);
    Turn(graph, 0.5);
    CHECK(Width(graph) == doctest::Approx(15.0));
    Turn(graph, 0.5);    // to the third
    CHECK(Width(graph) == doctest::Approx(20.0));
    Turn(graph, 0.5);
    CHECK(Width(graph) == doctest::Approx(25.0));
    Turn(graph, 0.5);    // to the first
    Turn(graph, 0.5);
    CHECK(Width(graph) == doctest::Approx(20.0));
    CHECK(graph.Animating());
}

TEST_CASE("PhaseAnimator: a trigger runs the phases once, and starts over in the middle of a run") {
    g_do.clear();
    Graph graph(Phases{.triggered = true});
    Lay(graph);
    Turn(graph, 0.1);
    CHECK_FALSE(graph.Animating());
    g_do["trigger"]();
    Lay(graph);
    CHECK(graph.Animating());
    Turn(graph, 0.0);
    Turn(graph, 1.0);
    CHECK(Width(graph) == doctest::Approx(20.0));
    Turn(graph, 0.5);
    CHECK(Width(graph) == doctest::Approx(25.0));
    g_do["trigger"]();   // to the second again
    Lay(graph);
    Turn(graph, 0.0);
    Turn(graph, 0.5);
    CHECK(Width(graph) == doctest::Approx(25.0));   // half of the way back, over what was left of the way there
    Turn(graph, 0.4);
    CHECK(Width(graph) == doctest::Approx(21.0));
    for (int i = 0; i < 5; ++i) Turn(graph, 1.0);
    CHECK(Width(graph) == 10.0);
    CHECK_FALSE(graph.Animating());
}

TEST_CASE("PhaseAnimator: a loop with no animation in it stops at the first phase") {
    Graph graph(Phases{.animation = Runtime::Animation::None()});
    Lay(graph);
    for (int i = 0; i < 12; ++i) Turn(graph, 0.01);
    CHECK(Width(graph) == 10.0);
    CHECK_FALSE(graph.Animating());
}

namespace {

struct Pose {
    double width = 10.0;
    Point at{};
};

} // namespace

TEST_CASE("KeyframeTimeline: the tracks run side by side, and a track that is over stays") {
    const KeyframeTimeline<Pose> line(Pose{}, {
        KeyframeTrack(&Pose::width, {LinearKeyframe(20, 1.0), MoveKeyframe(50), LinearKeyframe(60, 1.0)}),
        KeyframeTrack(&Pose::at, {LinearKeyframe(Point{4.0, 8.0}, 0.5)}),
    });
    CHECK(line.Duration() == 2.0);
    CHECK(line.Value(0.0).width == 10.0);
    CHECK(line.Value(0.25).at == Point{2.0, 4.0});
    CHECK(line.Value(0.5).width == doctest::Approx(15.0));
    CHECK(line.Value(1.5).width == doctest::Approx(55.0));
    CHECK(line.Value(1.5).at == Point{4.0, 8.0});
    CHECK(line.Value(9.0).width == 60.0);
}

TEST_CASE("KeyframeTimeline: cubic keyframes go through each other smoothly, and rest at both ends") {
    const KeyframeTimeline<double> line(0.0, {KeyframeTrack<double>({CubicKeyframe(10.0, 1.0), CubicKeyframe(20.0, 1.0), CubicKeyframe(0.0, 2.0)})});
    const auto speed = [&](double t) { return (line.Value(t + 1e-5) - line.Value(t - 1e-5)) / 2e-5; };
    CHECK(line.Value(1.0) == doctest::Approx(10.0));
    CHECK(speed(1.0 - 1e-4) == doctest::Approx(speed(1.0 + 1e-4)).epsilon(0.001));
    CHECK(speed(1.0) == doctest::Approx(10.0).epsilon(0.001));   // half of both sides, over a second
    CHECK(speed(1e-4) == doctest::Approx(0.0).epsilon(0.01));
    CHECK(speed(4.0 - 1e-4) == doctest::Approx(0.0).epsilon(0.01));
}

TEST_CASE("KeyframeTimeline: a spring takes the velocity it comes with, and lasts until it rests") {
    const KeyframeTimeline<double> line(0.0, {KeyframeTrack<double>({LinearKeyframe(10.0, 0.1), SpringKeyframe(10.0)})});
    CHECK(line.Value(0.15) > 11.0);
    CHECK(line.Duration() > 0.5);
    CHECK(line.Value(line.Duration()) == doctest::Approx(10.0).epsilon(0.0001));
    const KeyframeTimeline<double> cut(0.0, {KeyframeTrack<double>({SpringKeyframe(10.0, {.duration = 0.1}), LinearKeyframe(10.0, 1.0)})});
    CHECK(cut.Value(0.1) < 9.0);
    CHECK(cut.Value(0.6) == doctest::Approx((cut.Value(0.1) + 10.0) / 2.0));
}

namespace {

struct Jump {
    bool triggered = true;
    State<int> trigger = 0;
    Element body() {
        g_do["trigger"] = [this] { trigger = *trigger + 1; };
        const auto content = [](const Element& box, double y) { return Element(box).Offset(0.0, y); };
        const std::vector<KeyframeTrack<double>> tracks{KeyframeTrack<double>({LinearKeyframe(10.0, 1.0), LinearKeyframe(0.0, 1.0)})};
        return triggered ? Box(10.0).KeyframeAnimator(0.0, *trigger, content, tracks) : Box(10.0).KeyframeAnimator(0.0, content, tracks);
    }
};

double Top(Graph& graph) { return graph.Draw().front().frame.y; }

} // namespace

TEST_CASE("KeyframeAnimator: a trigger runs the tracks once, and goes on from where the value is") {
    g_do.clear();
    Graph graph(Jump{});
    Lay(graph);
    Turn(graph, 0.1);
    CHECK_FALSE(graph.Animating());
    const double rest = Top(graph);
    g_do["trigger"]();
    Lay(graph);
    Turn(graph, 0.1);   // the start
    CHECK(Top(graph) == rest);
    Turn(graph, 0.5);
    CHECK(Top(graph) - rest == doctest::Approx(5.0));
    g_do["trigger"]();
    Lay(graph);
    Turn(graph, 0.1);
    CHECK(Top(graph) - rest == doctest::Approx(6.0));
    Turn(graph, 0.5);
    CHECK(Top(graph) - rest == doctest::Approx(8.0));
    Turn(graph, 2.0);
    CHECK(Top(graph) == doctest::Approx(rest));
    CHECK_FALSE(graph.Animating());
}

TEST_CASE("KeyframeAnimator: without a trigger the tracks go round") {
    Graph graph(Jump{.triggered = false});
    Lay(graph);
    const double rest = Top(graph);
    Turn(graph, 0.1);
    Turn(graph, 2.5);
    CHECK(Top(graph) - rest == doctest::Approx(5.0));
    CHECK(graph.Animating());
}
