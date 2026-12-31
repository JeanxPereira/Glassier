// glassEffect on any view, and the glasses of a container over time, headless: what the scene of a leaf becomes as they come, go and join.
#include "../../Libraries/Glassier/Components/Glass/GlassContainers.h"
#include "../../Libraries/Glassier/Components/Hosting/HostedLeaf.h"

#include <Glassier/Components/GlassEffect.h>
#include <Glassier/Components/GlassEffectContainer.h>
#include <Glassier/Components/Toolbar.h>
#include <Glassier/Components/WindowToolbar.h>
#include <Glassier/Runtime/Input.h>

#include <doctest/doctest.h>

#include <functional>
#include <memory>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

Element Box(double width) {
    return Leaf({"box", [width](const ProposedSize&) { return Size{width, 40.0}; }, {}, nullptr});
}

DrawList Glasses(const DrawList& list) {
    DrawList out;
    for (const DrawItem& item : list)
        if (item.kind == GlassButtonKind) out.push_back(item);
    return out;
}

// A view's glasses at a time, as its leaf has them.
struct Stage {
    Graph graph;
    GlassContainers containers;
    DrawList items;
    GlassButtonScene scene;
    double time = 0.0;
    explicit Stage(Element root) : graph(std::move(root).Environment<LabelMeasureKey>(std::make_shared<FixedMeasure>())) { Step(0.0); }
    void Step(double seconds) {
        time += seconds;
        graph.Update();
        graph.Layout({600, 200});
        graph.Advance(seconds);
        items = Glasses(graph.Draw());
        scene = GlassButtonSceneOf(items, {}, 1.0);
        containers.Step(scene, items, {}, 1.0, time);
    }
    std::size_t Shapes() const {
        std::size_t n = 0;
        for (const GlassButtonGroup& group : scene.groups) n += group.shapes.size();
        return n;
    }
};

std::function<void(bool)> g_open;

struct Pair {
    State<bool> open = false;
    Namespace ns;
    double gap = 10.0;
    Element body() {
        g_open = [this](bool value) { WithAnimation(Animation::Default(), [&] { open = value; }); };
        std::vector<Element> row{Box(60).GlassEffect().GlassEffectID("a", ns.ID()).Id("a")};
        if (*open) row.push_back(Box(100).GlassEffect().GlassEffectID("b", ns.ID()).Id("b"));
        return GlassEffectContainer(20.0, HStack({VerticalAlignment::Center, gap}, std::move(row)));
    }
};

} // namespace

TEST_CASE("A glass effect is as large as its view, behind it, in the shape that was said") {
    Stage stage(HStack({VerticalAlignment::Center, 0.0}, Box(80).GlassEffect(), Box(60).GlassEffect(Glass::Clear(), ButtonBorderShape::RoundedRectangle(8.0)), Box(70).GlassEffect(Glass::Identity())));
    REQUIRE(stage.scene.groups.size() == 2);
    const GlassShape& capsule = stage.scene.groups[0].shapes[0];
    CHECK(capsule.configuration.Width == 80.0);
    CHECK(capsule.configuration.CornerRadius == 20.0);
    const GlassShape& corners = stage.scene.groups[1].shapes[0];
    CHECK(corners.x == 80.0);
    CHECK(corners.configuration.CornerRadius == 8.0);
    CHECK(corners.configuration.Variant == Material::Recipe::GlassVariant::Clear);
    // The glass is drawn before what is on it.
    const DrawList list = stage.graph.Draw();
    CHECK(list[0].kind == GlassButtonKind);
    CHECK(list[1].kind == "box");
    CHECK(LeavesOf(list).size() == 5);
}

TEST_CASE("A glass that comes into a container under an animation is on its way, its content with it, and then at rest as it was laid out") {
    Stage stage(Pair{});
    CHECK(stage.Shapes() == 1);
    CHECK_FALSE(stage.containers.Moving());
    g_open(true);
    stage.Step(0.0);
    CHECK(stage.containers.Moving());
    REQUIRE(stage.containers.Contents().contains(1));
    CHECK(stage.containers.Contents().at(1).effect.opacity < 0.5);
    CHECK(stage.containers.Contents().at(1).effect.blurRadius > 0.0);
    CHECK(stage.containers.Contents().at(0).effect.opacity == 1.0);
    for (int i = 0; i < 240 && stage.containers.Moving(); ++i) stage.Step(1.0 / 60.0);
    CHECK_FALSE(stage.containers.Moving());
    CHECK(stage.containers.Contents().empty());
    CHECK(stage.Shapes() == 2);
    CHECK(stage.scene.groups.size() == 1);
    // And out again: the glass goes on after it is no more in the view's description.
    g_open(false);
    stage.Step(0.0);
    stage.Step(1.0 / 60.0);
    CHECK(stage.containers.Moving());
    CHECK(stage.Shapes() == 2);
    for (int i = 0; i < 240 && (stage.containers.Moving() || stage.items.size() > 1); ++i) stage.Step(1.0 / 60.0);
    CHECK(stage.Shapes() == 1);
}


TEST_CASE("The glasses of a union are one, over the room of them all") {
    const NamespaceID ns{7};
    Stage stage(GlassEffectContainer(20.0, HStack({VerticalAlignment::Center, 30.0}, Box(60).GlassEffect().GlassEffectUnion("u", ns), Box(50).GlassEffect().GlassEffectUnion("u", ns), Box(40).GlassEffect())));
    REQUIRE(stage.Shapes() == 2);
    CHECK(stage.scene.groups[0].shapes[0].configuration.Width == 140.0);
    CHECK(stage.scene.groups[0].joined.size() == 1);
    CHECK_FALSE(stage.containers.Moving());
}

namespace {

// A view under the pointer, its glasses' flexes run on as their leaf runs them.
struct Pressed {
    Graph graph;
    InputRouter router;
    DrawList list;
    double time = 0.0;
    explicit Pressed(Element root) : graph(std::move(root).Environment<LabelMeasureKey>(std::make_shared<FixedMeasure>())) { Step(); }
    void Step(double seconds = 0.0) {
        time += seconds;
        graph.Update();
        graph.Layout({600, 60});
        list = ToolbarPlatters(graph.Draw());
        router.SetList(list, {});
        const DrawList glasses = Glasses(list);
        const GlassButtonScene scene = GlassButtonSceneOf(glasses, {}, 1.0);
        for (std::size_t i = 0; i < glasses.size(); ++i)
            if (GlassButtonMotion* const motion = Motion(glasses[i])) motion->Step(scene.hits[i], time);
    }
    void Settle() {
        for (int i = 0; i < 120; ++i) Step(1.0 / 60.0);
    }
    static GlassButtonMotion* Motion(const DrawItem& item) {
        const auto& drawing = *static_cast<const GlassButtonDrawing*>(item.payload.get());
        return drawing.effect ? drawing.effect->motion.get() : drawing.motion.get();
    }
};

} // namespace

TEST_CASE("A press on a window toolbar's button is its platter's too, and only that platter's") {
    int back = 0;
    Pressed stage(WindowToolbarView{{ToolbarSymbolItem("chevron.backward", [&back] { ++back; }), ToolbarSymbolItem("chevron.forward"), ToolbarTitle("Title"), ToolbarSymbolItem("plus", [] {}, false)}});
    const DrawList glasses = Glasses(stage.list);
    REQUIRE(glasses.size() == 2);
    const Rect& pair = glasses[0].frame;
    const Point at{pair.x + 12.0, pair.y + pair.height * 0.5};
    stage.router.Pointer(PointerPhase::Down, at);
    stage.Settle();
    const double lift = (pair.width + 2.5) / pair.width;
    CHECK(Pressed::Motion(glasses[0])->Flex().scaleX == doctest::Approx(lift).epsilon(1e-3));
    CHECK(Pressed::Motion(glasses[1])->Flex().scaleX == 1.0);
    CHECK(Pressed::Motion(glasses[0])->Glow().littleOpacity > 0.0);
    CHECK(back == 0);
    stage.router.Pointer(PointerPhase::Up, at);
    stage.Settle();
    CHECK(back == 1);
    CHECK(Pressed::Motion(glasses[0])->Flex().scaleX == doctest::Approx(1.0));
}

TEST_CASE("A press on an item of a toolbar's group is its platter's too") {
    Pressed stage(Toolbar(ToolbarGroup(ActionButton("One", [] {}), ActionButton("Two", [] {})), ToolbarGroup(ActionButton("Three", [] {}))));
    // The buttons', then the groups' platters.
    const DrawList glasses = Glasses(stage.list);
    REQUIRE(glasses.size() == 5);
    const Rect& group = glasses[3].frame;
    stage.router.Pointer(PointerPhase::Down, {group.x + 20.0, group.y + group.height * 0.5});
    stage.Settle();
    CHECK(Pressed::Motion(glasses[3])->Flex().scaleX > 1.0);
    CHECK(Pressed::Motion(glasses[4])->Flex().scaleX == 1.0);
    stage.router.Pointer(PointerPhase::Up, {group.x + 20.0, group.y + group.height * 0.5});
    stage.Settle();
    CHECK(Pressed::Motion(glasses[3])->Flex().scaleX == doctest::Approx(1.0));
}
