// The bridge from the Runtime to the glass (Components/GlassButtonScene): a Graph of glass buttons in a GlassEffectContainer
// turned into the host's shapes and the overlays, then painted over a body.
#include <Glassier/Components/GlassButtonScene.h>
#include <Glassier/Components/GlassEffectContainer.h>
#include "../Reference/GlassDrivers.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

Element Row(Appearance appearance = Appearance::Light, double scale = 1.0) {
    return std::move(GlassEffectContainer(std::nullopt,
                                          HStack({}, Button("Back"), Button("Share", "square.and.arrow.up"),
                                                 std::move(Button("Done")).Environment<ButtonStyleKey>(ButtonStyle::GlassProminent()))))
        .Environment<ButtonStyleKey>(ButtonStyle::GlassStyle())
        .Environment<LabelMeasureKey>(std::make_shared<FixedMeasure>())
        .Environment<AppearanceKey>(appearance)
        .Environment<DisplayScaleKey>(scale);
}

} // namespace

TEST_CASE("GlassEffectContainer: the buttons inside share its scope and spacing; a button outside has none") {
    Element root = std::move(HStack({}, GlassEffectContainer(24.0, HStack({}, Button("A"), Button("B"))), Button("C")))
                       .Environment<ButtonStyleKey>(ButtonStyle::GlassStyle())
                       .Environment<LabelMeasureKey>(std::make_shared<FixedMeasure>());
    Graph graph(std::move(root));
    graph.Update();
    graph.Layout({600, 200});
    std::vector<const GlassButtonDrawing*> drawings;
    for (const DrawItem& item : graph.Draw())
        if (item.kind == GlassButtonKind) drawings.push_back(static_cast<const GlassButtonDrawing*>(item.payload.get()));
    REQUIRE(drawings.size() == 3);
    REQUIRE(drawings[0]->container.has_value());
    REQUIRE(drawings[1]->container.has_value());
    CHECK(*drawings[0]->container == *drawings[1]->container);
    CHECK(drawings[0]->container->spacing == 24.0);
    CHECK_FALSE(drawings[2]->container.has_value());
}

// The smoothness reaches sdf_union as SwiftUI gives it (SDFLayer.update(shape:) 0x190e55040 setSmoothness:, CASDFLayer
// _copyRenderLayer 0x18e072970, LayerNode::apply's splat), while the field is in the frame's pixels (the placement's scale,
// emit_sdf_bounds_internal's): at 2x the container's spacing stays the number given, not twice it.
TEST_CASE("GlassButtonSceneOf: at 2x the shapes carry the scale and the container's spacing is handed on unscaled") {
    Element root = std::move(GlassEffectContainer(24.0, HStack({VerticalAlignment::Center, 0.0}, Button("Share"), Button("More"))))
                       .Environment<ButtonStyleKey>(ButtonStyle::GlassStyle())
                       .Environment<LabelMeasureKey>(std::make_shared<FixedMeasure>())
                       .Environment<DisplayScaleKey>(2.0);
    Graph graph(std::move(root));
    graph.Update();
    graph.Layout({600, 200});
    const GlassButtonScene scene = GlassButtonSceneOf(graph.Draw(), {0.0, 0.0}, 2.0);
    REQUIRE(scene.groups.size() == 1);
    REQUIRE(scene.groups[0].spacing.has_value());
    CHECK(*scene.groups[0].spacing == 24.0);
    REQUIRE(scene.groups[0].shapes.size() == 2);
    for (const GlassShape& shape : scene.groups[0].shapes) CHECK(shape.scale == 2.0);
    // HStack(spacing: 0): the two shapes touch, Share's right edge on More's left, in pixels.
    const GlassShape& share = scene.groups[0].shapes[0];
    const GlassShape& more = scene.groups[0].shapes[1];
    CHECK(share.x + share.configuration.Width * 2.0 == doctest::Approx(more.x));
}

TEST_CASE("GlassButtonSceneOf: a container's buttons are one group of shapes, placed and scaled; the labels are overlays") {
    Graph graph(Row(Appearance::Dark, 2.0));
    graph.Update();
    graph.Layout({600, 200});
    const DrawList list = graph.Draw();
    const Point origin {30.0, 40.0};
    const GlassButtonScene scene = GlassButtonSceneOf(list, origin, 2.0);
    REQUIRE(scene.groups.size() == 1);
    const GlassButtonGroup& group = scene.groups[0];
    CHECK(group.container);
    CHECK_FALSE(group.spacing.has_value());
    REQUIRE(group.shapes.size() == 3);
    REQUIRE(scene.hits.size() == 3);
    for (std::size_t i = 0; i < 3; ++i) {
        const GlassShape& shape = group.shapes[i];
        const Rect frame = scene.hits[i].frame;
        CHECK(shape.scale == 2.0);
        CHECK(shape.x == frame.x * 2.0);
        CHECK(shape.y == frame.y * 2.0);
        CHECK(shape.configuration.Width == frame.width);
        CHECK(shape.configuration.Height == frame.height);
        CHECK(shape.configuration.Appearance == Material::Recipe::GlassAppearance::Dark);
        // .regular outside a bar: the continuous rounded rectangle of radius 6.
        REQUIRE(shape.configuration.CornerRadius.has_value());
        CHECK(*shape.configuration.CornerRadius == 6.0);
        CHECK(shape.configuration.CornerCurve == 1u);
    }
    CHECK(scene.hits[0].frame.x >= origin.x);
    CHECK(scene.hits[0].frame.y >= origin.y);
    CHECK(scene.hits[1].frame.x > scene.hits[0].frame.x + scene.hits[0].frame.width);
    // Done is .glassProminent: its glass is tinted with the accent colour.
    CHECK(group.shapes[2].configuration.Tint.has_value());
    CHECK_FALSE(group.shapes[0].configuration.Tint.has_value());
    // The container's tint table is the material's: every shape holds it, Done's path carries its bit.
    for (const GlassShape& shape : group.shapes) CHECK(shape.configuration.Tints.size() == 1);
    CHECK(group.shapes[2].tintTags == 1);
    CHECK(group.shapes[0].tintTags == 0);
    CHECK(group.shapes[1].tintTags == 0);

    int labels = 0;
    for (const GlassButtonOverlay& overlay : scene.overlays)
        if (overlay.kind == GlassButtonPart::Kind::Label) {
            ++labels;
            CHECK(overlay.frame.x >= origin.x);
            CHECK(overlay.appearance == Appearance::Dark);
        }
    CHECK(labels == 3);
    CHECK(std::find(scene.seams.begin(), scene.seams.end(), "HostingRootPlacement") != scene.seams.end());

    // One container is one material: every shape's recipe takes the ShapeMetrics of all the container's shapes.
    std::vector<Material::Recipe::GlassShapeSize> sizes;
    for (const GlassShape& shape : group.shapes) sizes.push_back({shape.configuration.Width, shape.configuration.Height});
    const auto metrics = Material::Recipe::GlassShapeMetricsOf(sizes);
    REQUIRE(metrics.has_value());
    for (const GlassShape& shape : group.shapes) {
        REQUIRE(shape.configuration.Metrics.has_value());
        CHECK(shape.configuration.Metrics->MinimumDistance == metrics->MinimumDistance);
        CHECK(shape.configuration.Metrics->MinimumDistanceOfLargestArea == metrics->MinimumDistanceOfLargestArea);
    }
}

// The painters' gate on the recipe: whether a shape's glass is drawn and the seams it reached otherwise, ResolveGlass's answer,
// asked once per configuration (every field compared) and kept, the least recently used dropped past the capacity.
TEST_CASE("GlassGateCache: a configuration is resolved once and answered as ResolveGlass answers it") {
    Graph graph(Row(Appearance::Dark, 2.0));
    graph.Update();
    graph.Layout({600, 200});
    const GlassButtonScene scene = GlassButtonSceneOf(graph.Draw(), {0.0, 0.0}, 2.0);
    REQUIRE(scene.groups.size() == 1);
    REQUIRE(scene.groups[0].shapes.size() == 3);
    GlassGateCache cache;
    for (const GlassShape& shape : scene.groups[0].shapes) {
        const Material::Recipe::ResolvedGlass glass = Material::Recipe::ResolveGlass(shape.configuration);
        const GlassGate& gate = cache.Of(shape.configuration);
        CHECK(gate.drawn == !glass.GlassBackground.empty());
        CHECK(gate.seams == glass.Seams.Reached);
    }
    // Back and Share differ in their width only: three configurations, three resolutions; asked again, none.
    CHECK(cache.Resolutions() == 3);
    for (const GlassShape& shape : scene.groups[0].shapes) cache.Of(shape.configuration);
    CHECK(cache.Resolutions() == 3);
    // Any field ResolveGlass reads is in the key: a tint table's headroom, the diffusion, the metrics.
    Material::Recipe::GlassConfiguration other = scene.groups[0].shapes[2].configuration;
    REQUIRE(!other.Tints.empty());
    other.Tints[0].Headroom = 1.0f;
    cache.Of(other);
    CHECK(cache.Resolutions() == 4);
    other.Diffusion.Amount = other.Diffusion.Amount + 0.125f;
    cache.Of(other);
    CHECK(cache.Resolutions() == 5);
    other.Metrics.reset();
    cache.Of(other);
    CHECK(cache.Resolutions() == 6);
    // Bounded: past the capacity the least recently used is resolved anew.
    Material::Recipe::GlassConfiguration sized = scene.groups[0].shapes[0].configuration;
    for (std::size_t i = 0; i < GlassGateCache::kCapacity; ++i) {
        sized.Width = 100.0 + static_cast<double>(i);
        cache.Of(sized);
    }
    CHECK(cache.Size() == GlassGateCache::kCapacity);
    const std::size_t before = cache.Resolutions();
    cache.Of(scene.groups[0].shapes[0].configuration);
    CHECK(cache.Resolutions() == before + 1);
}

// The interactive flex on the glass (SwiftUICore 26B131, Components\GlassFlexGeometry.h): a button's flex transform is the entry's
// PlatformGlassInteractionState, and the container applies its matrix to the entry's path about the path frame's centre
// (GlassEffectContextResolvedData.resolvedPaths, 0x1911f3470; FixedRoundedRect.applying, 0x1912be978).
namespace {

bool HasSeam(const GlassButtonScene& scene, const std::string& name) {
    for (const std::string& seam : scene.seams)
        if (seam.substr(0, seam.find(':')) == name) return true;
    return false;
}

// The row with Back in `back`'s interaction state (a pressed or rolled-over button draws its fill).
Element PressedRow(InteractionState back, double scale) {
    return std::move(GlassEffectContainer(std::nullopt,
                                          HStack({}, Button("Back", back), Button("Share", "square.and.arrow.up"),
                                                 std::move(Button("Done")).Environment<ButtonStyleKey>(ButtonStyle::GlassProminent()))))
        .Environment<ButtonStyleKey>(ButtonStyle::GlassStyle())
        .Environment<LabelMeasureKey>(std::make_shared<FixedMeasure>())
        .Environment<AppearanceKey>(Appearance::Light)
        .Environment<DisplayScaleKey>(scale);
}

GlassButtonScene RowScene(std::vector<GlassFlexTransform> flex, double scale = 2.0, InteractionState back = InteractionState::Idle) {
    Graph graph(PressedRow(back, scale));
    graph.Update();
    graph.Layout({600, 200});
    const DrawList list = graph.Draw();
    return GlassButtonSceneOf(list, {30.0, 40.0}, scale, flex);
}

} // namespace

TEST_CASE("GlassButtonSceneOf: an identity or absent flex leaves every shape and overlay as it was, bit for bit") {
    const GlassButtonScene rest = RowScene({});
    const GlassButtonScene identity = RowScene({GlassFlexTransform{}, GlassFlexTransform{}, GlassFlexTransform{}});
    REQUIRE(identity.groups.size() == rest.groups.size());
    REQUIRE(identity.groups[0].shapes.size() == 3);
    for (std::size_t i = 0; i < 3; ++i) {
        const GlassShape& a = rest.groups[0].shapes[i];
        const GlassShape& b = identity.groups[0].shapes[i];
        CHECK(a.x == b.x);
        CHECK(a.y == b.y);
        CHECK(a.configuration.Width == b.configuration.Width);
        CHECK(a.configuration.Height == b.configuration.Height);
        CHECK(a.configuration.CornerRadius == b.configuration.CornerRadius);
    }
    REQUIRE(identity.overlays.size() == rest.overlays.size());
    for (std::size_t i = 0; i < rest.overlays.size(); ++i) {
        CHECK(identity.overlays[i].frame.x == rest.overlays[i].frame.x);
        CHECK(identity.overlays[i].frame.width == rest.overlays[i].frame.width);
        CHECK(identity.overlays[i].cornerRadius == rest.overlays[i].cornerRadius);
    }
    CHECK(identity.seams == rest.seams);
    CHECK_FALSE(HasSeam(identity, "FlexContentRaster"));
}

TEST_CASE("GlassButtonSceneOf: a lifted button's glass is its frame under the flex's matrix about its centre; the others stay") {
    const GlassButtonScene rest = RowScene({}, 2.0, InteractionState::Pressed);
    const double lift = 1.0 + 2.5 / 52.0;
    const GlassButtonScene lifted = RowScene({GlassFlexTransform{lift, lift, 0.0, 0.0}}, 2.0, InteractionState::Pressed);
    const Rect frame = rest.hits[0].glassFrame;
    const GlassFlexMatrix matrix = GlassFlexPathMatrix({lift, lift, 0.0, 0.0}, frame);
    const Rect expected = GlassFlexApplyToRect(frame, matrix);
    const GlassShape& shape = lifted.groups[0].shapes[0];
    CHECK(shape.x == expected.x * 2.0);
    CHECK(shape.y == expected.y * 2.0);
    CHECK(shape.configuration.Width == expected.width);
    CHECK(shape.configuration.Height == expected.height);
    // Back is a rounded rectangle of radius 6 (kind 0): the corner size scales with the matrix.
    REQUIRE(shape.configuration.CornerRadius.has_value());
    CHECK(*shape.configuration.CornerRadius == static_cast<float>(6.0 * lift));
    CHECK(shape.configuration.CornerCurve == 1u);
    CHECK(shape.configuration.Width > rest.groups[0].shapes[0].configuration.Width);
    // The centre stays where it was.
    CHECK(shape.x / 2.0 + shape.configuration.Width / 2.0 == doctest::Approx(frame.x + frame.width / 2.0));
    CHECK(shape.y / 2.0 + shape.configuration.Height / 2.0 == doctest::Approx(frame.y + frame.height / 2.0));
    for (std::size_t i = 1; i < 3; ++i) {
        CHECK(lifted.groups[0].shapes[i].x == rest.groups[0].shapes[i].x);
        CHECK(lifted.groups[0].shapes[i].configuration.Width == rest.groups[0].shapes[i].configuration.Width);
    }
    // The hits are the rest geometry, the pointer's.
    CHECK(lifted.hits[0].frame.x == rest.hits[0].frame.x);
    CHECK(lifted.hits[0].glassFrame.width == rest.hits[0].glassFrame.width);
    CHECK(lifted.hits[0].flex.has_value());
    // What is on the glass is content of the same entry: the fill's frame follows, and the label goes the glass's way.
    bool fill = false;
    for (std::size_t i = 0; i < lifted.overlays.size(); ++i) {
        const GlassButtonOverlay& overlay = lifted.overlays[i];
        const GlassButtonOverlay& before = rest.overlays[i];
        if (overlay.kind == GlassButtonPart::Kind::Label || overlay.kind == GlassButtonPart::Kind::Symbol) {
            CHECK(overlay.frame.x == before.frame.x);
            CHECK(overlay.flex.a == (overlay.button == 0 ? lift : 1.0));
            CHECK(overlay.flex.tx == doctest::Approx(overlay.button == 0 ? matrix.tx : 0.0));
        }
        if (overlay.kind == GlassButtonPart::Kind::Fill && overlay.frame.x != before.frame.x) fill = true;
    }
    CHECK(fill);
    CHECK(HasSeam(lifted, "FlexContentRaster"));
    CHECK_FALSE(HasSeam(lifted, "FlexEllipticalCorners"));
}

TEST_CASE("GlassButtonSceneOf: a stretch makes the corners elliptical, a seam; the glass takes the smaller corner radius") {
    const GlassButtonScene rest = RowScene({});
    const GlassButtonScene stretched = RowScene({GlassFlexTransform{}, GlassFlexTransform{1.08, 1.02, 0.3, 0.0}});
    const GlassShape& shape = stretched.groups[0].shapes[1];
    REQUIRE(shape.configuration.CornerRadius.has_value());
    // Share is a rounded rectangle of radius 6: the corner size becomes (6 * 1.08, 6 * 1.02), the smaller one is taken.
    CHECK(*shape.configuration.CornerRadius == static_cast<float>(6.0 * 1.02));
    CHECK(shape.configuration.Width == doctest::Approx(rest.groups[0].shapes[1].configuration.Width * 1.08));
    CHECK(HasSeam(stretched, "FlexEllipticalCorners"));
}

TEST_CASE("GlassButtonFlexedShapeOf: the capsule's ends follow the matrix; the circle takes its bounds as a seam") {
    const Rect frame{20.0, 20.0, 100.0, 28.0};
    const GlassButtonFlexedShape lifted = GlassButtonFlexedShapeOf(BorderShape::Capsule, ControlSize::Large, frame, {1.04, 1.04, 0.0, 0.0});
    CHECK_FALSE(lifted.elliptical);
    CHECK(lifted.cornerRadius == doctest::Approx(14.0 * 1.04));
    CHECK(lifted.frame.height == doctest::Approx(28.0 * 1.04));
    const GlassButtonFlexedShape rest = GlassButtonFlexedShapeOf(BorderShape::Capsule, ControlSize::Large, frame, {});
    CHECK(rest.frame.x == frame.x);
    CHECK(rest.frame.width == frame.width);
    CHECK(rest.cornerRadius == 14.0);
    CHECK_FALSE(rest.elliptical);
    const Rect square{20.0, 20.0, 28.0, 28.0};
    const GlassButtonFlexedShape circle = GlassButtonFlexedShapeOf(BorderShape::Circle, ControlSize::Large, square, {1.1, 1.0, 0.0, 0.0});
    CHECK(circle.frame.width == doctest::Approx(28.0 * 1.1));
    CHECK(circle.elliptical);
}

// The glow of an interactive glass button (SwiftUICore FlexEffectModifier.body, Components\GlassHostGlow.h): the scene says which
// buttons have one to draw and where their glass is, the painter draws it after the glass's group and before the label.
namespace {

Material::Glow::GlowValues VisibleGlow() {
    Material::Glow::GlowValues values;
    values.bigOpacity = 0.6;
    values.littleOpacity = 0.4;
    values.radius = 60.0;
    values.x = 20.0;
    values.y = 12.0;
    values.scale = 1.0;
    values.unstable = true;
    return values;
}

GlassButtonScene GlowScene(std::vector<Material::Glow::GlowValues> glow, double scale = 2.0, InteractionState back = InteractionState::Idle,
                           std::vector<GlassFlexTransform> flex = {}) {
    Graph graph(PressedRow(back, scale));
    graph.Update();
    graph.Layout({600, 200});
    return GlassButtonSceneOf(graph.Draw(), {30.0, 40.0}, scale, flex, glow);
}

} // namespace

TEST_CASE("GlassButtonSceneOf: a glow is carried for a button whose opacity is positive, with the glass it draws over") {
    const GlassButtonScene none = GlowScene({});
    CHECK(none.glows.empty());
    // Opacities of zero draw nothing (FlexEffectModifier's overlay needs one positive): no glow is carried.
    CHECK(GlowScene({Material::Glow::GlowValues{}, Material::Glow::GlowValues{}, Material::Glow::GlowValues{}}).glows.empty());

    std::vector<Material::Glow::GlowValues> glow(3);
    glow[1] = VisibleGlow();
    const GlassButtonScene scene = GlowScene(glow);
    REQUIRE(scene.glows.size() == 1);
    const GlassButtonGlow& one = scene.glows[0];
    CHECK(one.button == 1);
    CHECK(one.group == 0);
    CHECK(one.shape == 1);
    CHECK(one.values.bigOpacity == 0.6);
    CHECK_FALSE(one.dark);
    // The glass's rectangle the glow is clipped to: the shape's size in points and its corner radius.
    const GlassShape& shape = scene.groups[0].shapes[1];
    CHECK(one.size.width == shape.configuration.Width);
    CHECK(one.size.height == shape.configuration.Height);
    CHECK(one.cornerRadius > 0.0);
    // Everything else of the scene is as without the glow.
    CHECK(scene.groups[0].shapes[1].x == none.groups[0].shapes[1].x);
    CHECK(scene.overlays.size() == none.overlays.size());
}

TEST_CASE("GlassButtonSceneOf: a flexed button's glow is clipped to the flexed glass, its corner radius the flexed one") {
    const double lift = 1.0 + 2.5 / 52.0;
    std::vector<Material::Glow::GlowValues> glow(1);
    glow[0] = VisibleGlow();
    const GlassButtonScene rest = GlowScene(glow, 2.0, InteractionState::Pressed);
    const GlassButtonScene lifted = GlowScene(glow, 2.0, InteractionState::Pressed, {GlassFlexTransform{lift, lift, 0.0, 0.0}});
    REQUIRE(rest.glows.size() == 1);
    REQUIRE(lifted.glows.size() == 1);
    CHECK(lifted.glows[0].size.width == doctest::Approx(rest.glows[0].size.width * lift));
    CHECK(lifted.glows[0].cornerRadius == doctest::Approx(rest.glows[0].cornerRadius * lift));
}

