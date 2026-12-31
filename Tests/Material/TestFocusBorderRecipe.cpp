// The layers of the glass at the edge of what has the focus on Apple TV (Material/Recipe/FocusBorderRecipe.h); its recipe is TestTvRecipes.cpp's.
#include <Glassier/Material/FocusBorderRecipe.h>
#include <Glassier/Material/GlassRecipe.h>

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace Glassier::Material::Recipe;

TEST_CASE("The focus border is an inner glow, a key, a fill and an edge, in this order and with no backdrop") {
    GlassConfiguration configuration;
    configuration.Variant = GlassVariant::FocusBorder;
    configuration.Appearance = GlassAppearance::Dark;
    configuration.Width = 306.0, configuration.Height = 184.0, configuration.CornerRadius = 30.0, configuration.CornerCurve = 1;
    const ResolvedGlass glass = ResolveGlass(configuration);
    for (const std::string& seam : glass.Seams.Reached) MESSAGE(seam);
    CHECK(glass.Seams.Reached.empty());
    std::vector<std::string> kinds;
    for (const GlassLayer& layer : glass.Layers)
        if (layer.Kind.starts_with("SDFLayer.") && !layer.Kind.starts_with("SDFLayer.group")) kinds.push_back(layer.Kind);
    CHECK(kinds == std::vector<std::string>{"SDFLayer.shadow", "SDFLayer.glassHighlight", "SDFLayer.glassHighlight", "SDFLayer.gradient"});
}
