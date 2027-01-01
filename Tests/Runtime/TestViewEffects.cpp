// Runtime's effects on what a view draws: opacity(_:), clipped() and the default transition's fade, and a Divider's axis.

#include <Glassier/Components/Primitives.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <cmath>
#include <numbers>

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

Element Box(double w, double h) {
    LeafOptions leaf;
    leaf.kind = "Box", leaf.sizing = [w, h](const ProposedSize&) { return Size{w, h}; };
    return Leaf(std::move(leaf));
}

// Frames of a sixtieth until nothing moves.
void Settle(Graph& graph) {
    for (int frame = 0; frame < 600 && graph.Animating(); ++frame) graph.Advance(1.0 / 60.0);
}

DrawList Draw(Element root, Size size) {
    Graph graph(std::move(root));
    graph.Update();
    graph.Layout(size);
    return graph.Draw();
}

} // namespace

TEST_CASE("Runtime: opacities multiply down the tree and leave the layout alone") {
    const DrawList list = Draw(VStack({HorizontalAlignment::Leading, 0.0}, Box(10, 10).Opacity(0.5), Box(20, 10)).Opacity(0.5), {100, 100});
    REQUIRE(list.size() == 2);
    CHECK(list[0].opacity == doctest::Approx(0.25));
    CHECK(list[1].opacity == doctest::Approx(0.5));
    CHECK(list[1].frame.y == doctest::Approx(10.0));
}

TEST_CASE("Runtime: a blur is cut by what is around it, none is no layer of its own, and two spread as far as both") {
    const auto blurred = [](double radius) { return Draw(Box(20, 10).Blur(radius).Frame(20.0, 10.0).Clipped(4.0), {20, 10}); };
    const DrawList far = blurred(3.0);
    REQUIRE(far.size() == 1);
    CHECK(far[0].blur == doctest::Approx(3.0));
    CHECK(far[0].transform);
    CHECK_FALSE(far[0].clip);
    REQUIRE(far[0].outerClip);
    CHECK(far[0].outerClip->cornerRadius == doctest::Approx(4.0));
    const DrawList sharp = blurred(0.0);
    REQUIRE(sharp.size() == 1);
    CHECK(sharp[0].blur == 0.0);
    CHECK_FALSE(sharp[0].transform);
    CHECK(sharp[0].clip);
    CHECK(Draw(Box(20, 10).Blur(3.0).Blur(4.0), {20, 10}).at(0).blur == doctest::Approx(5.0));
}

TEST_CASE("Runtime: a clip is the element's bounds, met with the clip around it; round corners stay whole in it") {
    const auto drawn = [](double inner, double outer) { return Draw(Box(50, 50).Frame(20.0, 20.0, Alignment::TopLeading()).Clipped(inner).Offset(10.0, 0.0).Frame(20.0, 20.0).Clipped(outer), {20, 20}); };
    const DrawList square = drawn(0.0, 0.0);
    REQUIRE(square.size() == 1);
    CHECK(square[0].clip->frame == Rect{10.0, 0.0, 10.0, 20.0});
    CHECK(square[0].within.Plain());
    const DrawList round = drawn(4.0, 0.0);
    CHECK(round[0].clip->frame == Rect{10.0, 0.0, 20.0, 20.0});
    CHECK(round[0].clip->cornerRadius == doctest::Approx(4.0));
    REQUIRE(round[0].within.clip);
    CHECK(round[0].within.clip->frame == Rect{0.0, 0.0, 20.0, 20.0});
    CHECK(drawn(0.0, 6.0)[0].within.clip->cornerRadius == doctest::Approx(6.0));
}

TEST_CASE("Runtime: a transform in perspective goes back, and one after another is both") {
    const DrawTransform far{0.9, 0.1, -0.2, 1.1, 12.0, -7.0, 0.002, -0.001}, near{1.2, 0.0, 0.3, 0.8, -4.0, 9.0, -0.001, 0.0015};
    for (const Point p : {Point{0, 0}, {40, 10}, {-20, 35}}) {
        const Point back = far.Inverse()(far(p)), both = far.After(near)(p), one = far(near(p));
        CHECK(back.x == doctest::Approx(p.x));
        CHECK(back.y == doctest::Approx(p.y));
        CHECK(both.x == doctest::Approx(one.x));
        CHECK(both.y == doctest::Approx(one.y));
    }
    const Point fixed = far.About({5, 6}).After(DrawTransform{})({5, 6}), origin = far({0, 0});
    CHECK(fixed.x == doctest::Approx(origin.x + 5.0));
    CHECK(fixed.y == doctest::Approx(origin.y + 6.0));
}

TEST_CASE("Runtime: a turn about the upright axis brings one side nearer and leaves the middle") {
    const DrawList list = Draw(Box(100, 50).Rotation3DEffect(60.0, {}), {100, 50});
    REQUIRE(list.size() == 1);
    REQUIRE(list[0].within.transform);
    const DrawTransform& t = *list[0].within.transform;
    CHECK(t({50, 25}).x == doctest::Approx(50.0));
    CHECK(t({50, 0}).y == doctest::Approx(0.0));
    // A side at 50 from the axis is 50 sin 60 from the plane, seen from 100 away: the right one goes back, as the turn takes x to -z.
    const double depth = 50.0 * std::sin(std::numbers::pi / 3.0), left = 1.0 / (1.0 - depth / 100.0), right = 1.0 / (1.0 + depth / 100.0);
    CHECK(t({0, 0}).x == doctest::Approx(50.0 - 25.0 * left));
    CHECK(t({0, 0}).y == doctest::Approx(25.0 - 25.0 * left));
    CHECK(t({100, 50}).x == doctest::Approx(50.0 + 25.0 * right));
    CHECK(t({100, 50}).y == doctest::Approx(25.0 + 25.0 * right));
    // A flat turn is rotationEffect's.
    const DrawTransform flat = *Draw(Box(100, 50).Rotation3DEffect(30.0, {.x = 0, .y = 0, .z = 2}), {100, 50})[0].within.transform, turned = *Draw(Box(100, 50).RotationEffect(30.0), {100, 50})[0].within.transform;
    CHECK(flat({10, 20}).x == doctest::Approx(turned({10, 20}).x));
    CHECK(flat({10, 20}).y == doctest::Approx(turned({10, 20}).y));
}

TEST_CASE("Runtime: an effect is on each leaf, what is inside it is counted from it, and filters in a row are one list") {
    const Color black{0, 0, 0, 1};
    const DrawList list = Draw(HStack({VerticalAlignment::Center, 0.0}, Box(10, 10).ScaleEffect(2.0), Box(10, 10).Clipped(3.0)).Saturation(0.5).Brightness(0.25).Shadow(black, 4.0).ScaleEffect(0.5).Clipped(), {20, 10});
    REQUIRE(list.size() == 2);
    for (const DrawItem& item : list) {
        REQUIRE(item.effect);
        CHECK(item.effect->kind == DrawEffect::Kind::Filters);
        REQUIRE(item.effect->filters.size() == 2);
        CHECK(item.effect->filters[0].kind == ColorFilter::Kind::Saturation);
        CHECK(item.effect->filters[1].amount == doctest::Approx(0.25));
        CHECK(item.effect->space.Plain());
        REQUIRE(item.effect->around);
        CHECK(item.effect->around->kind == DrawEffect::Kind::Shadow);
        CHECK(item.effect->around->shadow.radius == doctest::Approx(4.0));
        REQUIRE(item.effect->around->space.transform);
        CHECK(item.effect->around->space.transform->a == doctest::Approx(0.5));
        CHECK(item.effect->around->space.clip);
        CHECK_FALSE(item.effect->around->around);
    }
    CHECK(list[0].within.transform->a == doctest::Approx(2.0));
    CHECK(list[0].transform->a == doctest::Approx(1.0));   // for the pointer, all of them
    CHECK(list[1].within.Plain());
    CHECK(list[1].clip->cornerRadius == doctest::Approx(3.0));
    CHECK_FALSE(Draw(Box(10, 10).Saturation(1.0).HueRotation(0.0), {10, 10})[0].effect);
}

TEST_CASE("Runtime: a group has the opacity around it, and a mask's leaves are not among the view's") {
    const DrawList group = Draw(HStack({VerticalAlignment::Center, 0.0}, Box(10, 10).Opacity(0.5), Box(10, 10)).CompositingGroup().Opacity(0.25), {20, 10});
    REQUIRE(group.size() == 2);
    CHECK(group[0].opacity == doctest::Approx(0.5));
    CHECK(group[1].opacity == doctest::Approx(1.0));
    CHECK(group[0].effect->opacity == doctest::Approx(0.25));
    CHECK(group[0].effect->node == group[1].effect->node);
    const DrawList masked = Draw(Box(20, 10).Mask(Box(4, 4), Alignment::TopLeading()).Opacity(0.5), {20, 10});
    REQUIRE(masked.size() == 1);
    REQUIRE(masked[0].effect);
    REQUIRE(masked[0].effect->mask);
    REQUIRE(masked[0].effect->mask->size() == 1);
    CHECK(masked[0].effect->mask->front().frame.width == doctest::Approx(4.0));
    CHECK(masked[0].effect->mask->front().frame.x == doctest::Approx(0.0));
    CHECK(masked[0].effect->mask->front().opacity == doctest::Approx(1.0));
}

TEST_CASE("Runtime: a background extension goes on under what covers the edges it meets, and no further") {
    Graph graph(VStack({HorizontalAlignment::Leading, 0.0}, Box(100, 40).BackgroundExtensionEffect(), Box(50, 60).BackgroundExtensionEffect()));
    graph.SetCovered({5.0, 30.0, 0.0, 7.0});
    graph.Update();
    graph.Layout({100, 100});
    const DrawList list = graph.Draw();
    REQUIRE(list.size() == 2);
    CHECK(list[0].effect->beyond == DrawEffect::Reach{.top = 5.0, .left = 30.0, .bottom = 0.0, .right = 7.0});
    CHECK(list[1].effect->beyond == DrawEffect::Reach{.left = 30.0});
}

namespace {
struct Toggled {
    std::function<void(bool)>* set;
    State<bool> shown = false;
    Element body() {
        *set = [state = std::make_shared<State<bool>>(shown)](bool on) { *state = on; };
        std::vector<Element> children;
        children.push_back(Box(10, 10));
        if (*shown) children.push_back(Box(10, 10).Id("late"));
        return VStack({HorizontalAlignment::Leading, 0.0}, std::move(children));
    }
};
} // namespace

TEST_CASE("Runtime: a view inserted under an animation fades in and one removed fades out before it goes") {
    std::function<void(bool)> set;
    Graph graph(Element(Toggled{&set}));
    graph.Update(), graph.Layout({100, 100});
    WithAnimation(Animation::Default(), [&] { set(true); });
    graph.Update(), graph.Layout({100, 100});
    REQUIRE(graph.Draw().size() == 2);
    CHECK(ShownOpacity(graph.Draw()[1]) == doctest::Approx(0.0));
    graph.Advance(0.1);
    const double part = ShownOpacity(graph.Draw()[1]);
    CHECK(part > 0.0);
    CHECK(part < 1.0);
    Settle(graph);
    CHECK(ShownOpacity(graph.Draw()[1]) == doctest::Approx(1.0).epsilon(0.001));
    WithAnimation(Animation::Default(), [&] { set(false); });
    graph.Update(), graph.Layout({100, 100});
    graph.Advance(0.1);
    REQUIRE(graph.Draw().size() == 2);
    CHECK(ShownOpacity(graph.Draw()[0]) < 1.0);   // the one that leaves is drawn first
    Settle(graph);
    graph.Update(), graph.Layout({100, 100});
    CHECK(graph.Draw().size() == 1);
}

TEST_CASE("Divider: across in a VStack, upright in an HStack") {
    const DrawList across = Draw(VStack({HorizontalAlignment::Leading, 0.0}, Box(10, 10), Components::Divider()), {100, 100});
    CHECK(across[1].frame.height == doctest::Approx(1.0));
    CHECK(across[1].frame.width == doctest::Approx(100.0));
    const DrawList upright = Draw(HStack({VerticalAlignment::Center, 0.0}, Box(10, 10), Components::Divider()), {100, 40});
    CHECK(upright[1].frame.width == doctest::Approx(1.0));
    CHECK(upright[1].frame.height == doctest::Approx(40.0));
    // A modifier that lays it out leaves it the stack's axis.
    const DrawList framed = Draw(HStack({VerticalAlignment::Center, 0.0}, Box(10, 10), Components::Divider().Frame({.height = 16.0})), {100, 40});
    CHECK(framed[1].frame.width == doctest::Approx(1.0));
    CHECK(framed[1].frame.height == doctest::Approx(16.0));
}
