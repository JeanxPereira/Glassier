// The glass container's frame drawn by GlassHost (GlassContainerPainter.h): the frame's elements grouped into Effects by their
// display materials (ResolvedStorage.Data.append, DisplayMaterial.id), each Effect's GlassHost call, and the painting.
#include <Glassier/Components/GlassContainerPlan.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <iostream>
#include <string>

using namespace Glassier;
using namespace Glassier::Components;
using GlassContainer::FrameElement;

namespace {

FrameElement Still(GlassContainer::StableID stable, Rect frame) {
    FrameElement e;
    e.stableID = stable;
    e.frame = frame;
    return e;
}

// An element materializing in at progress p: the end glass G, the start glass G2 (adjustMaterializedEntry's).
FrameElement In(GlassContainer::StableID stable, Rect frame, double p) {
    FrameElement e = Still(stable, frame);
    e.startGlass = GlassContainer::MaterializeStartGlass(e.glass);
    e.materializeProgress = p;
    e.transition = FrameElement::Transition::MaterializeIn;
    e.contentOpacity = 0.25;
    e.contentBlurRadius = 6.0;
    e.contentScale = {1.1, 0, 0, 0, 1.2, 0, -3, -4, 1};
    return e;
}

// An element materializing out at progress p: the start glass G, the end glass G2.
FrameElement Out(GlassContainer::StableID stable, Rect frame, double p) {
    FrameElement e = Still(stable, frame);
    e.startGlass = e.glass;
    e.glass = GlassContainer::MaterializeStartGlass(e.glass);
    e.materializeProgress = p;
    e.transition = FrameElement::Transition::MaterializeOut;
    e.leaving = true;
    return e;
}

bool Has(const std::vector<std::string>& seams, const char* name) {
    return std::find(seams.begin(), seams.end(), name) != seams.end();
}

} // namespace

TEST_CASE("GlassContainerPlan: still elements of one glass are one Effect; a materializing one is an Effect of its own") {
    GlassContainer::ContainerFrame frame;
    frame.elements = {Still(1, {0, 0, 44, 44}), Still(2, {52, 0, 120, 44})};
    std::vector<GlassContainerEffect> effects = GlassContainerEffectsOf(frame);
    REQUIRE(effects.size() == 1);
    CHECK(effects[0].elements == std::vector<std::size_t>{0, 1});
    CHECK_FALSE(effects[0].forAnimation);

    // Inserting: key 0 G and key 1 G2 differ from a still element's G alone; leaving: key 0 G2, key 1 G.
    frame.elements = {Still(1, {0, 0, 44, 44}), In(3, {200, 0, 44, 44}, 0.3), Still(2, {52, 0, 120, 44}), Out(4, {300, 0, 44, 44}, 0.5)};
    effects = GlassContainerEffectsOf(frame);
    REQUIRE(effects.size() == 3);
    CHECK(effects[0].elements == std::vector<std::size_t>{0, 2});
    CHECK_FALSE(effects[0].forAnimation);
    CHECK(effects[1].elements == std::vector<std::size_t>{1});
    CHECK(effects[1].forAnimation);
    CHECK(effects[2].elements == std::vector<std::size_t>{3});
    CHECK(effects[2].forAnimation);
    CHECK_FALSE(GlassDisplayMaterialIDEquals(frame.elements[1], frame.elements[3]));
    CHECK(GlassDisplayMaterialIDEquals(frame.elements[0], frame.elements[2]));
}

TEST_CASE("GlassContainerPlan: the plan's calls -- Compose for one still element, ComposeContainer for more, ComposeMaterialize "
          "at the glass's weight with the content effect") {
    GlassContainer::ContainerFrame frame;
    frame.elements = {Still(1, {0, 0, 44, 44})};
    GlassContainerPlan plan = GlassContainerPlanOf(frame, {10, 20}, 2.0, 24.0);
    REQUIRE(plan.steps.size() == 1);
    CHECK(plan.steps[0].kind == GlassContainerStep::Kind::Lone);
    REQUIRE(plan.steps[0].shapes.size() == 1);
    CHECK(plan.steps[0].shapes[0].x == 20.0);
    CHECK(plan.steps[0].shapes[0].y == 40.0);
    CHECK(plan.steps[0].shapes[0].scale == 2.0);

    frame.elements = {Still(1, {0, 0, 44, 44}), Still(2, {52, 0, 120, 44}), In(3, {200, 0, 52.8, 44}, 0.3),
                      Out(4, {300, 0, 44, 44}, 0.25)};
    plan = GlassContainerPlanOf(frame, {0, 0}, 1.0, 24.0);
    REQUIRE(plan.steps.size() == 3);
    CHECK(plan.steps[0].kind == GlassContainerStep::Kind::Container);
    CHECK(plan.steps[0].spacing == 24.0);
    CHECK(plan.steps[0].shapes.size() == 2);
    CHECK(plan.steps[0].shapes[1].configuration.Width == 120.0);
    CHECK(plan.steps[1].kind == GlassContainerStep::Kind::Materialize);
    CHECK(plan.steps[1].elements == std::vector<std::size_t>{2});
    CHECK(plan.steps[1].progress == 0.3);
    CHECK(plan.steps[1].shapes[0].configuration.Width == 52.8);
    CHECK(plan.steps[1].shapes[0].x == 200.0);
    CHECK(plan.steps[1].effect.opacity == 0.25);
    CHECK(plan.steps[1].effect.blurRadius == 6.0);
    CHECK(plan.steps[1].effect.scaleX == 1.1);
    CHECK(plan.steps[1].effect.scaleY == 1.2);
    // Leaving, the glass G is the start: its weight is 1 - p.
    CHECK(plan.steps[2].kind == GlassContainerStep::Kind::Materialize);
    CHECK(plan.steps[2].progress == 0.75);
    // The ComposeMaterialize shape is the end glass's configuration with neither identity flag: the host mixes it itself.
    CHECK(plan.steps[2].shapes[0].configuration.Variant == frame.elements[0].glass.configuration.Variant);
    for (const char* seam : {"EffectOrder", "EffectGeneration", "EffectGlassID", "EffectContent"}) CHECK(Has(plan.seams, seam));
    CHECK_FALSE(Has(plan.seams, "MaterializeEffectField"));

    // Two elements materializing in one update: one Effect, each drawn by its own call at the first entry's progress.
    frame.elements = {In(5, {0, 0, 44, 44}, 0.4), In(6, {100, 0, 44, 44}, 0.4)};
    plan = GlassContainerPlanOf(frame, {0, 0}, 1.0, 24.0);
    REQUIRE(plan.steps.size() == 2);
    CHECK(plan.steps[0].kind == GlassContainerStep::Kind::Materialize);
    CHECK(plan.steps[1].kind == GlassContainerStep::Kind::Materialize);
    CHECK(plan.steps[1].progress == 0.4);
    CHECK(Has(plan.seams, "MaterializeEffectField"));
}

TEST_CASE("GlassContainerPlan: a container that materializes a glass beside a still one gives two Effects every frame of the "
          "transition, one after it settles") {
    GlassContainer::Container container({24.0, {400, 100}, 1.0});
    GlassContainer::Item a;
    a.implicitID = 1;
    a.frame = {0, 0, 44, 44};
    container.Update({a}, Runtime::Transaction{});
    GlassContainer::Item c;
    c.implicitID = 2;
    c.frame = {300, 0, 44, 44};
    c.transition = Runtime::GlassEffectTransition::Materialize();
    Runtime::Transaction animated;
    animated.animation = Runtime::Animation::Default();
    container.Update({a, c}, animated);
    int frames = 0;
    while (container.Animating() && frames < 600) {
        container.Advance(1.0 / 60.0);
        const GlassContainer::ContainerFrame frame = container.Frame();
        if (!container.Animating()) break;
        const GlassContainerPlan plan = GlassContainerPlanOf(frame, {0, 0}, 1.0, 24.0);
        REQUIRE(plan.steps.size() == 2);
        CHECK(plan.steps[0].kind == GlassContainerStep::Kind::Lone);
        CHECK(plan.steps[1].kind == GlassContainerStep::Kind::Materialize);
        ++frames;
    }
    CHECK(frames > 10);
    const GlassContainerPlan settled = GlassContainerPlanOf(container.Frame(), {0, 0}, 1.0, 24.0);
    REQUIRE(settled.steps.size() == 1);
    CHECK(settled.steps[0].kind == GlassContainerStep::Kind::Container);
}

