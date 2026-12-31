// The bridge from a Runtime search field to pixels (Components/SearchFieldPainter): the scene of a toolbar search field.
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/SearchFieldScene.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

SearchFieldScene SceneOf(Appearance appearance, double scale) {
    SearchFieldView view{"Search", {}, false, true, false, false};
    Graph graph(std::move(Element(view))
                    .Environment<AppearanceKey>(appearance)
                    .Environment<LabelMeasureKey>(std::make_shared<FixedMeasure>())
                    .Environment<GlassDiffusionKey>(GlassDiffusion::Amount(0.25f)));
    graph.Update();
    graph.Layout({240, 100});
    return SearchFieldSceneOf(graph.Draw(), {30.0, 40.0}, scale);
}

bool Has(const std::vector<std::string>& seams, const std::string& name) {
    return std::any_of(seams.begin(), seams.end(), [&](const std::string& s) { return s.rfind(name, 0) == 0; });
}

} // namespace

TEST_CASE("SearchFieldSceneOf: a toolbar field outside a bar is a regular glass capsule of 240 x 36 with the quinary fill over it") {
    const SearchFieldScene scene = SceneOf(Appearance::Light, 2.0);
    REQUIRE(scene.frames.size() == 1);
    CHECK(scene.frames[0].x == 30.0);
    CHECK(scene.frames[0].y == 40.0);
    CHECK(scene.frames[0].width == 240.0);
    CHECK(scene.frames[0].height == 36.0);
    REQUIRE(scene.glass.size() == 1);
    const GlassShape& glass = scene.glass[0];
    CHECK(glass.configuration.Variant == Material::Recipe::GlassVariant::Regular);
    CHECK(glass.configuration.Width == 240.0);
    CHECK(glass.configuration.Height == 36.0);
    CHECK(glass.x == 60.0);
    CHECK(glass.y == 80.0);
    CHECK(glass.scale == 2.0);
    REQUIRE(!scene.overlays.empty());
    const SearchFieldOverlay& fill = scene.overlays[0];
    CHECK(fill.kind == SearchFieldPart::Kind::Fill);
    CHECK(fill.opacity == 0.75);
    CHECK(fill.color.a == HierarchicalColor(HierarchicalLevel::Quinary, Appearance::Light).a);
    CHECK(fill.cornerRadius == 18.0);
    CHECK(Has(scene.seams, "GlassDiffusionRecipe"));
    CHECK(Has(scene.seams, "SearchFieldGlassCheck"));
}

TEST_CASE("SearchFieldView: the environment's glass diffusion reaches the drawing") {
    SearchFieldView view{"Search", {}, false, true, false, false};
    Graph graph(std::move(Element(view)).Environment<GlassDiffusionKey>(GlassDiffusion::Amount(0.25f)));
    graph.Update();
    graph.Layout({600, 100});
    const DrawList list = graph.Draw();
    REQUIRE(list.size() == 1);
    CHECK(static_cast<const SearchFieldDrawing*>(list[0].payload.get())->diffusion == GlassDiffusion::Amount(0.25f));
}
