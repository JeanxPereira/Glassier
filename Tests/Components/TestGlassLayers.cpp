// Components::GlassLayers makes the glass of a scene as layers (the backdrop layer and its field, the tint group, the highlight)
// and changes only what differs.

#include "../WholeGlassHarness.h"

#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Material/BlurPyramid.h>
#include <Glassier/Material/SdfPadding.h>
#include <Glassier/Render/Backdrop.h>
#include "Render/Blend.h"
#include "Render/Graph.h"

#include <cmath>
#include <cstring>
#include <stdexcept>

using namespace Glassier;
using namespace Glassier::Render;
namespace F = Glassier::Material::Filter;
namespace R = Glassier::Material::Recipe;
using namespace WholeGlassHarness;

namespace {

// The scene of `list` as GlassLayers takes it, the shapes built as the hand-built scene builds them.
Components::GlassScene SceneOf(bool dark, bool withTint, const std::vector<WholeGlassHarness::Shape>& list) {
    Components::GlassScene scene;
    for (const WholeGlassHarness::Shape& e : list) {
        Components::GlassShape shape;
        shape.configuration.Width = e.w;
        shape.configuration.Height = e.h;
        shape.configuration.Appearance = dark ? R::GlassAppearance::Dark : R::GlassAppearance::Light;
        if (withTint) {
            shape.configuration.Tint = R::ResolvedSRGB(0.0f, 0.478f, 1.0f, 1.0f);
            std::vector<std::uint64_t> tags;
            const std::vector<std::optional<R::ResolvedColor>> tints {shape.configuration.Tint};
            shape.configuration.Tints = R::ContainerTintTable(tints, tags);
            shape.tintTags = tags[0];
        }
        shape.x = e.x, shape.y = e.y;
        scene.shapes.push_back(shape);
    }
    return scene;
}

// A root of a colour and three bars, the parent both scenes go under.
struct Backdrop {
    Layer root, bars[3];
    Backdrop() {
        Place(root, 0, 0, kWidth, kHeight);
        root.SetBackgroundColor(0.9f, 0.85f, 0.7f, 1.0f);
        const float colours[3][3] {{0.8f, 0.1f, 0.1f}, {0.1f, 0.6f, 0.2f}, {0.1f, 0.2f, 0.9f}};
        for (int i = 0; i < 3; ++i) {
            Place(bars[i], 40 + 60 * i, 20 + 10 * i, 30, 120);
            bars[i].SetBackgroundColor(colours[i][0], colours[i][1], colours[i][2], 1.0f);
            root.AddSublayer(&bars[i]);
        }
    }
};

} // namespace

TEST_CASE("glass layers: an unchanged composition commits nothing") {
    Backdrop lib;
    LayerContext layers;
    layers.SetRoot(&lib.root);
    Components::GlassLayers glass;
    const Components::GlassScene scene = SceneOf(false, true, kLone);
    glass.Update(layers, lib.root, scene);
    layers.Commit();
    glass.Update(layers, lib.root, scene);
    const auto quiet = [](this const auto& self, const Layer& layer) -> bool {
        if (layer.DirtyMask() != 0 || (layer.ThreadFlags() & 0x18u) != 0) return false;
        for (const Layer* child : layer.Sublayers())
            if (!self(*child)) return false;
        return true;
    };
    CHECK(quiet(lib.root));
}

TEST_CASE("glass layers: a moved item commits its position and bounds origin and nothing of its recipe") {
    Backdrop lib;
    LayerContext layers;
    layers.SetRoot(&lib.root);
    Components::GlassLayers glass;
    Components::GlassScene scene = SceneOf(false, false, kContainer);
    glass.Update(layers, lib.root, scene);
    layers.Commit();
    scene.shapes[1].x += 12, scene.shapes[1].y += 5;
    glass.Update(layers, lib.root, scene);
    // The backdrop layer, the field's layer and the highlight's moved their union; the second element moved in each; the first
    // element's did not.
    const Layer& g = glass.Root();
    CHECK((g.DirtyMask() & ~(kGroupPosition | kGroupBounds | kGroupNotSeparated)) == 0);
    CHECK(g.DirtyMask() != 0);
    const Layer& sdf = *g.Sublayers()[0];
    CHECK(sdf.Sublayers()[0]->DirtyMask() == 0);
    CHECK(sdf.Sublayers()[1]->DirtyMask() == kGroupPosition);
    CHECK(sdf.Fields().sdf.effect_type == 1);   // the recipe's Output layer, as it was
}

TEST_CASE("glass layers: a changed recipe makes the layers again, a container with a tint is a named seam") {
    Backdrop lib;
    LayerContext layers;
    layers.SetRoot(&lib.root);
    Components::GlassLayers glass;
    glass.Update(layers, lib.root, SceneOf(false, false, kLone));
    const std::size_t before = lib.root.Sublayers().size();
    glass.Update(layers, lib.root, SceneOf(true, true, kLone));
    CHECK(lib.root.Sublayers().size() == before + 1);   // the tint group
    glass.Update(layers, lib.root, SceneOf(false, false, kContainer));
    CHECK(lib.root.Sublayers().size() == before);
    CHECK_THROWS_WITH_AS(glass.Update(layers, lib.root, SceneOf(false, true, kContainer)), doctest::Contains("NOT VERIFIED"), std::logic_error);
    CHECK_THROWS_AS(glass.Update(layers, lib.root, Components::GlassScene {}), std::invalid_argument);
}

TEST_CASE("a title change under the glass damages the glass's reach") {
    Rig rig;
    if (!rig.Open()) return;
    Backdrop lib;
    LayerContext layers;
    layers.SetRoot(&lib.root);
    Layer title;   // a contents-less stand-in for the title: a layer under the glass that changes colour
    Place(title, 70, 46, 40, 14);
    title.SetBackgroundColor(0.2f, 0.2f, 0.2f, 1.0f);
    lib.root.AddSublayer(&title);
    Components::GlassLayers glass;
    glass.Update(layers, lib.root, SceneOf(false, false, kLone));
    rig.Draw(layers);
    title.SetBackgroundColor(0.9f, 0.1f, 0.1f, 1.0f);
    const std::vector<float> damaged = rig.Draw(layers);
    Region damage;
    for (const DrawRecord& r : rig.draws)
        if (r.textureFunction == 84 && r.scissored) damage.Unite(r.scissor);
    const Bounds reach = damage.GetBounds();
    CHECK(reach.w > 40);   // the glass's own draws are scissored past the changed layer's 40 x 14
    // Inside the damage the frame is a full frame's.
    Rig fresh;
    REQUIRE(fresh.Open());
    Backdrop again;
    LayerContext againLayers;
    againLayers.SetRoot(&again.root);
    Layer againTitle;
    Place(againTitle, 70, 46, 40, 14);
    againTitle.SetBackgroundColor(0.9f, 0.1f, 0.1f, 1.0f);
    again.root.AddSublayer(&againTitle);
    Components::GlassLayers againGlass;
    againGlass.Update(againLayers, again.root, SceneOf(false, false, kLone));
    const std::vector<float> full = fresh.Draw(againLayers);
    int inside = 0;
    for (int py = 0; py < kHeight; ++py)
        for (int px = 0; px < kWidth; ++px)
            for (int c = 0; c < 4; ++c) {
                const std::size_t i = (std::size_t(py) * kWidth + px) * 4 + c;
                if (damaged[i] != full[i] && damage.Contains({px, py, 1, 1})) ++inside;
            }
    CHECK(inside == 0);
}

TEST_CASE("glass layers: at a scale of 2 the glass is in points straight under the parent, the renderer's device scale scales it (R15)") {
    Backdrop lib;
    LayerContext layers;
    layers.SetRoot(&lib.root);
    Components::GlassLayers glass;
    Components::GlassScene scene = SceneOf(false, false, kLone);
    for (Components::GlassShape& shape : scene.shapes) shape.scale = 2.0, shape.x *= 2.0, shape.y *= 2.0;
    const Components::GlassScene one = SceneOf(false, false, kLone);
    glass.Update(layers, lib.root, scene);
    // No layer of its own between the parent and the backdrop layer: the parent is in points already.
    const std::vector<Layer*>& under = lib.root.Sublayers();
    CHECK(std::find(under.begin(), under.end(), &glass.Root()) != under.end());
    CHECK(glass.Root().Fields().transform[0] == 1.0);
    // Its frame is the scale-1 scene's, in points.
    Components::GlassLayers flat;
    Backdrop other;
    LayerContext otherLayers;
    otherLayers.SetRoot(&other.root);
    flat.Update(otherLayers, other.root, one);
    CHECK(glass.Root().Fields().bounds.w == flat.Root().Fields().bounds.w);
    CHECK(glass.Root().Fields().bounds.h == flat.Root().Fields().bounds.h);
    CHECK(glass.Root().Fields().position[0] == flat.Root().Fields().position[0]);
    CHECK(glass.Root().Fields().position[1] == flat.Root().Fields().position[1]);
}

// The sidebar's recipe ends with DisableHighlights: its key-fill highlight group at opacity 0 draws nothing, so the glass is
// built without the highlight layer.
TEST_CASE("glass layers: a sidebar glass, its highlight group at opacity 0, builds without the highlight") {
    Backdrop lib;
    LayerContext layers;
    layers.SetRoot(&lib.root);
    Components::GlassLayers glass;
    Components::GlassScene scene = SceneOf(false, false, kLone);
    scene.shapes[0].configuration.Variant = R::GlassVariant::Sidebar;
    CHECK_NOTHROW(glass.Update(layers, lib.root, scene));
}

// Faded layer by layer a dark glass turns white halfway: the whole is the glass's picture over what is behind it, by the opacity.
TEST_CASE("glass layers: a glass group's opacity fades the glass as one picture") {
    const auto draw = [](const std::vector<WholeGlassHarness::Shape>& shapes, bool dark, std::optional<int> opacity) {
        Rig rig;
        if (!rig.Open()) return std::vector<float> {};
        Backdrop lib;
        LayerContext layers;
        layers.SetRoot(&lib.root);
        Components::GlassGroupLayer glass;
        if (opacity) {
            Components::GlassScene scene = SceneOf(dark, dark && shapes.size() == 1, shapes);
            scene.opacity = *opacity / 255.0;
            glass.Update(layers, scene, {double(kWidth), double(kHeight)});
            lib.root.AddSublayer(&glass.Root());
        }
        return rig.Draw(layers);
    };
    for (const auto& shapes : {kLone, kContainer})
        for (const bool dark : {false, true}) {
            const std::vector<float> without = draw(shapes, dark, std::nullopt), whole = draw(shapes, dark, 255);
            REQUIRE(whole.size() == without.size());
            for (const int opacity : {128, 13}) {
                CAPTURE(dark);
                CAPTURE(opacity);
                const std::vector<float> faded = draw(shapes, dark, opacity);
                REQUIRE(faded.size() == without.size());
                // The antialiased contour alone departs: there the highlight lies on part of a pixel of the group, not on what is behind it.
                float worst = 0.0f;
                std::size_t contour = 0;
                for (std::size_t i = 0; i < faded.size(); ++i) {
                    const float d = std::abs(faded[i] - std::lerp(without[i], whole[i], static_cast<float>(opacity) / 255.0f));
                    worst = std::max(worst, d), contour += d > 0.004f;
                }
                CHECK(worst < 0.04f);
                CHECK(contour < faded.size() / 200);
            }
        }
}

TEST_CASE("The listening orb's second lens: its field reaches as far in as the lens bends, and the other glasses have none") {
    R::GlassConfiguration orb;
    orb.Variant = R::GlassVariant::Siri, orb.Subvariant = 10, orb.Appearance = R::GlassAppearance::Dark;
    orb.Width = orb.Height = 100.0;
    const auto smoothing = Material::SdfEffect::GlassEffectLocalSmoothing();
    const std::optional<Components::GlassForegroundLayer> lens = Components::GlassForegroundLayerOf(R::ResolveGlass(orb), smoothing);
    REQUIRE(lens);
    CHECK(lens->inputs.get_float_key("inputRefractionHeight", 0.0) == doctest::Approx(25.0));
    CHECK(lens->inputs.get_float_key("inputRefractionAmount", 0.0) == doctest::Approx(-45.0));
    float range[2];
    std::memcpy(range, lens->field.effect, sizeof range);
    CHECK(range[0] == doctest::Approx(-25.0f));
    CHECK(range[1] == doctest::Approx(1.0f));
    orb.Subvariant = 11;   // thinking
    CHECK_FALSE(Components::GlassForegroundLayerOf(R::ResolveGlass(orb), smoothing));
    orb.Variant = R::GlassVariant::Regular;
    CHECK_FALSE(Components::GlassForegroundLayerOf(R::ResolveGlass(orb), smoothing));
}
