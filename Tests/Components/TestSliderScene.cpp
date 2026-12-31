// The bridge from a Runtime slider to pixels (Components/SliderPainter): the scene of a slider at rest and pressed, and the
// capsules and shadows its overlays paint.
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Components/SliderScene.h>
#include <Glassier/Material/GlassRecipe.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <string>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

SliderScene SceneOf(double value, InteractionState state, Appearance appearance = Appearance::Light, double scale = 1.0) {
    Graph graph(std::move(Slider(value, state)).Environment<AppearanceKey>(appearance));
    graph.Update();
    graph.Layout({200, 100});
    return SliderSceneOf(graph.Draw(), {10.0, 20.0}, scale);
}

bool Has(const std::vector<std::string>& seams, const std::string& name) {
    return std::any_of(seams.begin(), seams.end(), [&](const std::string& s) { return s.rfind(name, 0) == 0; });
}

} // namespace

TEST_CASE("SliderSceneOf: at rest the track, the fill and the white knob with its two read shadows; no glass") {
    const SliderScene scene = SceneOf(0.5, InteractionState::Idle);
    REQUIRE(scene.hits.size() == 1);
    CHECK(scene.hits[0].frame.x == 10.0);
    CHECK(scene.hits[0].frame.y == 20.0);
    CHECK(scene.hits[0].frame.width == 200.0);
    CHECK(scene.hits[0].frame.height == 16.0);
    CHECK(scene.hits[0].knobLength == 20.0);
    CHECK(scene.glass.empty());
    // The track's .quaternary layer, the fill's tint, .quaternary and tint-at-0.75 layers (kind 1, the window appearing active; the
    // transparent ones are not painted), the knob.
    REQUIRE(scene.under.size() == 5);
    CHECK(scene.under[0].kind == SliderPart::Kind::Track);
    CHECK(scene.under[0].frame.y == 20.0 + 5.0); // a 6 pt track centred in 16
    CHECK(scene.under[0].frame.height == 6.0);
    CHECK(scene.under[0].color.a == HierarchicalColor(HierarchicalLevel::Quaternary, Appearance::Light).a);
    CHECK(scene.under[1].kind == SliderPart::Kind::Fill);
    CHECK(scene.under[2].kind == SliderPart::Kind::Fill);
    CHECK(scene.under[3].kind == SliderPart::Kind::Fill);
    const SliderOverlay& knob = scene.under[4];
    CHECK(knob.kind == SliderPart::Kind::KnobFill);
    CHECK(knob.frame.x == 10.0 + 10.0 + 0.5 * 180.0 - 10.0);
    CHECK(knob.frame.width == 20.0);
    CHECK(knob.color.r == 1.0f);
    CHECK(knob.color.a == 1.0f);
    REQUIRE(knob.shadows.size() == 2);
    CHECK(knob.shadows[0].radius == 2.0);
    CHECK(knob.shadows[0].y == 1.0);
    CHECK(knob.shadows[1].radius == 12.0);
    CHECK(knob.shadows[1].y == 3.0);
    CHECK(knob.shadows[0].color.a == 0.1f);
    CHECK(Has(scene.seams, "SliderShadowRadius"));
    CHECK(Has(scene.seams, "KnobBorder"));
}

TEST_CASE("SliderSceneOf: pressed, the knob is a glass shape grown by 1.25 and the white knob is not painted") {
    const SliderScene scene = SceneOf(0.25, InteractionState::Pressed, Appearance::Dark, 2.0);
    REQUIRE(scene.glass.size() == 1);
    const GlassShape& glass = scene.glass[0];
    CHECK(glass.configuration.Width == 25.0);
    CHECK(glass.configuration.Height == 20.0);
    CHECK(glass.configuration.Appearance == Material::Recipe::GlassAppearance::Dark);
    CHECK(glass.scale == 2.0);
    const double center = 10.0 + 10.0 + 0.25 * 180.0;
    CHECK(glass.x == (center - 12.5) * 2.0);
    CHECK(glass.y == (20.0 + 8.0 - 10.0) * 2.0);
    for (const SliderOverlay& overlay : scene.under) CHECK(overlay.kind != SliderPart::Kind::KnobFill);
    CHECK_FALSE(Has(scene.seams, "SliderMaterial"));
    CHECK(Has(scene.seams, "GlassDiffusionRecipe"));
}
