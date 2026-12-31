// Task 6, R2: the space of its own (prepare_layer_image ~1953-2006 and the QuadNode at ~2165: the scale rounded to 1/65536,
// the kept transform, the colour moved onto the QuadNode), maybe_concatenate's gate on prepare_layer's QuadNode, and the L
// flag 0x40000000 that sends the opacity after a filter (QuadNode26B131.md, section R2 and the space-of-its-own steps).

#include "../RenderHarness.h"

#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Material/GlassRecipe.h>
#include "../Reference/GlassDrivers.h"
#include "Render/Blur.h"
#include <Glassier/Render/Filter.h>
#include "Render/Graph.h"
#include <Glassier/Render/Layer.h>
#include "Render/Renderer.h"
#include "Render/Update.h"

using namespace Harness;

namespace {

constexpr int kField = 128;
constexpr Bounds kAll {0, 0, kField, kField};

std::shared_ptr<const Filter> Blur(double radius) {
    auto f = Filter::Make(Filter::kGaussianBlur);
    f->values.set_numbers("inputRadius", {radius});
    return f;
}

std::array<double, 16> Scale(double s) {
    return {s, 0, 0, 0, 0, s, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
}

// A context, a persistent destination, the tree's context and a renderer over them.
struct Rig {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context;
    Surface* destination = nullptr;
    std::unique_ptr<Renderer> renderer;
    LayerContext layers;

    bool Open() {
        context = MakeContext(gpu);
        if (!context) return false;
        std::string error;
        SurfaceProperties properties;
        properties.format = PixelFormat::Bgra8Unorm;
        destination = context->CreateSurface(kAll, kKept, properties, "destination", &error);
        REQUIRE_MESSAGE(destination != nullptr, error);
        renderer = Renderer::Create(*context);
        renderer->SetDestination(destination);
        return true;
    }
    Surface* Make(const Bounds& bounds, std::uint32_t flags = kExactSize | kPersistent | 0xF) {
        std::string error;
        SurfaceProperties properties;
        if ((flags & kGaussianBlurSurfaceFlags) == 0) properties.format = PixelFormat::Bgra8Unorm;
        Surface* s = context->CreateSurface(bounds, flags, properties, "test", &error);
        REQUIRE_MESSAGE(s != nullptr, error);
        Frame* frame = context->BeginFrame(&error);
        REQUIRE_MESSAGE(frame != nullptr, error);
        frame->PushSurface(s, true, 0);
        frame->PopSurface();
        REQUIRE_MESSAGE(context->EndFrame(FrameEnd::Wait, &error), error);
        return s;
    }
    std::vector<float> Draw() {
        layers.Commit();
        Update update(kAll, 1);
        update.AddContext(layers);
        update.AddedAllContexts();
        std::string error;
        REQUIRE_MESSAGE(renderer->Render(update, &error), error);
        REQUIRE_MESSAGE(context->Wait(&error), error);
        return Pixels(destination, kAll);
    }
    std::vector<float> Pixels(const Surface* s, const Bounds& b) {
        std::string error;
        std::vector<float> got;
        REQUIRE_MESSAGE(context->ReadBack(s, 0, b, got, &error), error);
        return got;
    }
};

struct Prepared {
    Update update;
    Graph graph;
    explicit Prepared(Rig& rig) : update(kAll, 1), graph(kAll) {
        rig.layers.Commit();
        update.AddContext(rig.layers);
        update.AddedAllContexts();
        graph.SetContext(rig.context.get());
        graph.Prepare(update.Roots(), Region(kAll));
    }
};

} // namespace

TEST_CASE("Render::OwnSpace: the scale is rounded to 1/65536 and the kept transform undoes the rounded one") {
    F::Transform t;
    t.flags = F::Transform::kMatrix;
    t.m[0] = t.m[5] = 0.9;
    t.m[10] = t.m[15] = 1.0;
    t.m[12] = 10.0, t.m[13] = 20.0;
    SUBCASE("a scale: r = round(s * 65536) = 58982; the fresh transform is diag(r / 65536) with no translation") {
        const OwnSpace o = OwnSpaceOf(t, 6);
        const double r = std::round(0.9 * 65536.0);
        CHECK(r == 58982.0);
        CHECK((o.fresh.flags & F::Transform::kMatrix) == 0);
        CHECK((o.fresh.flags & F::Transform::kScale) != 0);
        CHECK(o.fresh.scale == r * 0.0000152587890625);
        CHECK(o.fresh.scale_recip == 1.0 / (r * 0.0000152587890625));
        CHECK(o.fresh.m[0] == r * 0.0000152587890625);
        CHECK(o.fresh.m[5] == r * 0.0000152587890625);
        CHECK(o.fresh.m[12] == 0.0);
        CHECK(o.fresh.m[13] == 0.0);
        // scale_2d(65536 / r) with the matrix bit scales the first eight doubles only (0x18ddb23c8): the translation stays.
        const double k = 65536.0 / r;
        CHECK((o.kept.flags & F::Transform::kMatrix) != 0);
        CHECK(o.kept.m[0] == 0.9 * k);
        CHECK(o.kept.m[5] == 0.9 * k);
        CHECK(o.kept.m[10] == 1.0);
        CHECK(o.kept.m[12] == 10.0);
        CHECK(o.kept.m[13] == 20.0);
        CHECK(o.kept.m[15] == 1.0);
    }
    SUBCASE("a turned matrix: s is the mean of the rows' lengths") {
        const double c = std::cos(0.5), s = std::sin(0.5);
        t.m[0] = 0.9 * c, t.m[1] = 0.9 * s, t.m[4] = -0.9 * s, t.m[5] = 0.9 * c;
        const OwnSpace o = OwnSpaceOf(t, 4);
        CHECK(o.fresh.scale == std::round(((std::sqrt(t.m[0] * t.m[0] + t.m[1] * t.m[1]) + std::sqrt(t.m[4] * t.m[4] + t.m[5] * t.m[5])) * 0.5) * 65536.0) * 0.0000152587890625);
    }
    SUBCASE("a unit matrix keeps s = 1: nothing is scaled") {
        t.m[0] = t.m[5] = 1.0;
        const OwnSpace o = OwnSpaceOf(t, 4);
        CHECK(o.fresh.scale == 1.0);
        CHECK((o.fresh.flags & F::Transform::kScale) == 0);
        CHECK(o.kept.m[0] == 1.0);
    }
    SUBCASE("a flag-form transform's scale is its +128") {
        F::Transform u;
        u.flags = F::Transform::kScale;
        u.scale = 0.5, u.scale_recip = 2.0;
        u.m[0] = u.m[5] = 0.5, u.m[10] = u.m[15] = 1.0, u.m[12] = 3.0, u.m[13] = 4.0;
        const OwnSpace o = OwnSpaceOf(u, 7);
        CHECK(o.fresh.scale == 0.5);
        CHECK((o.kept.flags & F::Transform::kScale) == 0);   // 0.5 * 2 = 1: bit 3 clears
        CHECK(o.kept.scale == 1.0);
        CHECK(o.kept.m[12] == 3.0);
    }
    SUBCASE("requirement 8 wants the identity: both stay as they are, the fresh one the identity") {
        const OwnSpace o = OwnSpaceOf(t, 8);
        CHECK(o.fresh.scale == 1.0);
        CHECK(o.fresh.m[0] == 1.0);
        CHECK(o.kept.m[0] == 0.9);
        CHECK(o.kept.m[12] == 10.0);
    }
}

TEST_CASE("Render::OwnSpace: a turned filtered layer is filtered unturned, and a QuadNode with its colour puts its space back") {
    Rig rig;
    if (!rig.Open()) return;
    Layer a;
    a.SetBounds({0, 0, 40, 40});
    a.SetPosition(64, 64);
    a.SetBackgroundColor(1, 0, 0, 1);
    a.SetOpacity(0.5f);
    const double c = std::cos(0.5), s = std::sin(0.5);
    a.SetTransform({c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
    a.SetFilters({Blur(8)});
    rig.layers.SetRoot(&a);
    Prepared p(rig);
    GraphLayer& layer = *p.graph.Roots()[0];
    REQUIRE(layer.top->kind == NodeKind::Quad);
    Node* filter = layer.top->sources[0];
    REQUIRE(filter != nullptr);
    CHECK(filter->kind == NodeKind::Filter);
    CHECK(filter->sources[0] == layer.layerNode);
    CHECK(filter->state.transform == layer.layerNode->state.transform);
    CHECK(layer.top->state.transform != layer.layerNode->state.transform);
    CHECK(layer.layerNode->state.transform->m[1] == 0.0);
    // The opacity is the quad's: the layer is drawn into its own space whole.
    CHECK(layer.layerNode->state.colour == 0x3C003C003C003C00ull);
    CHECK(layer.top->state.colour != 0x3C003C003C003C00ull);
}

TEST_CASE("Render::OwnSpace: a turned filtered layer draws (mat4_invert and mat4_unapply_inverse_to_rect, R14)") {
    Rig rig;
    if (!rig.Open()) return;
    Layer a;
    a.SetBounds({0, 0, 40, 40});
    a.SetPosition(64, 64);
    a.SetBackgroundColor(1, 0, 0, 1);
    const double c = std::cos(0.5), s = std::sin(0.5);
    a.SetTransform({c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
    a.SetFilters({Blur(8)});
    rig.layers.SetRoot(&a);
    // A blur's requirement 4 fails for a turn: the space of its own, whose ROI needs the inverse of the matrix.
    std::vector<float> got;
    REQUIRE_NOTHROW(got = rig.Draw());
    const auto alpha = [&](int x, int y) { return got[4 * static_cast<std::size_t>(y * kField + x) + 3]; };
    CHECK(alpha(64, 64) > 0.9f);       // the turned square's centre
    CHECK(alpha(0, 0) == 0.0f);        // far from it
    // The blur spreads past the turned square's own reach: its corner at (64, 64) + 20 * sqrt(2) is 28 pixels out, the blur reaches beyond.
    int partial = 0;
    for (std::size_t i = 3; i < got.size(); i += 4) partial += got[i] > 0.02f && got[i] < 0.98f;
    CHECK(partial > 100);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::OwnSpace: a blur and a glass under a scale draw in the scaled space, no QuadNode (GM's materialize scale)") {
    Rig rig;
    if (!rig.Open()) return;
    Layer a;
    a.SetBounds({0, 0, 40, 40});
    a.SetPosition(64, 64);
    a.SetBackgroundColor(1, 0, 0, 1);
    a.SetTransform(Scale(0.9));
    a.SetFilters({Blur(8)});
    rig.layers.SetRoot(&a);
    const std::vector<float> got = rig.Draw();
    // The tree of the same layer, prepared on a second rig (a context's commit is taken once).
    Rig second;
    if (!second.Open()) return;
    Layer b;
    b.SetBounds({0, 0, 40, 40});
    b.SetPosition(64, 64);
    b.SetBackgroundColor(1, 0, 0, 1);
    b.SetTransform(Scale(0.9));
    b.SetFilters({Blur(8)});
    second.layers.SetRoot(&b);
    Prepared p(second);
    GraphLayer& layer = *p.graph.Roots()[0];
    CHECK(layer.top->kind == NodeKind::Filter);
    // The reading: gaussianBlur asks 4 (rectilinear) and passes a scale; the glass filters ask 0 and pass anything.
    F::Transform t;
    t.flags = F::Transform::kMatrix;
    t.m[0] = t.m[5] = 0.9, t.m[10] = t.m[15] = 1.0;
    CHECK(TestSourceRequirement(4, t));
    CHECK(TestSourceRequirement(0, t));
    // The blur's sigma is the radius times the transform's scale: the spread reaches 8 * 0.9 * 2.8 = 20 pixels from the
    // scaled rectangle (46 .. 82).
    CHECK(got[4 * static_cast<std::size_t>(64 * kField + 30) + 3] > 0.0f);
    CHECK(got[4 * static_cast<std::size_t>(64 * kField + 24) + 3] == 0.0f);
}

namespace {

namespace R = Glassier::Material::Recipe;

// root (a colour and a bar) < the glass layer G (backdrop, glassBackground over its "sdf" field) < "sdf" < its element: the
// glass of TestRenderWholeGlass without the tint and the highlight.
struct LoneGlass {
    Layer root, bar, g, sdf, element;
    explicit LoneGlass(LayerContext& layers, double scale) {
        root.SetBounds({0, 0, kField, kField});
        root.SetPosition(kField / 2.0, kField / 2.0);
        root.SetBackgroundColor(0.9f, 0.85f, 0.7f, 1.0f);
        bar.SetBounds({0, 0, 30, 100});
        bar.SetPosition(64, 64);
        bar.SetBackgroundColor(0.8f, 0.1f, 0.1f, 1.0f);
        root.AddSublayer(&bar);
        Components::GlassShape shape;
        shape.configuration.Width = 80;
        shape.configuration.Height = 40;
        const R::ResolvedGlass glass = R::ResolveGlass(shape.configuration);
        g.SetBounds({0, 0, 80, 40});
        g.SetPosition(64, 64);
        BackdropRecord record;
        record.flags = BackdropRecord::kEnabled;
        record.marginWidth = static_cast<float>(R::BackgroundFilterSdfBackdropMargin(glass.Background));
        g.SetBackdrop(record);
        auto background = Filter::Make(Filter::kGlassBackground);
        background->values = Platform::GlassFilterKeys(glass.GlassBackground);
        background->SetSourceSublayerName("sdf");
        g.SetFilters({background});
        sdf.SetBounds({0, 0, 80, 40});
        sdf.SetPosition(40, 20);
        sdf.SetName("sdf");
        sdf.SetSdfLayer(Components::GlassFieldLayerOf(glass));
        element.SetBounds({0, 0, 80, 40});
        element.SetPosition(40, 20);
        element.SetCornerRadius(glass.Shape.CornerRadius);
        element.SetCornerCurve(static_cast<std::uint8_t>(glass.Shape.CornerCurve));
        SdfElement sdfElement;
        sdfElement.gradientOvalization = glass.Shape.Ovalization;
        element.SetSdfElement(sdfElement);
        sdf.AddSublayer(&element);
        g.AddSublayer(&sdf);
        if (scale != 1.0) g.SetTransform(Scale(scale));
        root.AddSublayer(&g);
        layers.SetRoot(&root);
    }
};

} // namespace

TEST_CASE("Render::OwnSpace: a glass layer under a scale (GM's materialize): requirement 0, no QuadNode, the glass drawn scaled") {
    Rig plain, scaled, tree;
    if (!plain.Open() || !scaled.Open() || !tree.Open()) return;
    LoneGlass one(plain.layers, 1.0), small(scaled.layers, 0.9), shape(tree.layers, 0.9);
    const std::vector<float> full = plain.Draw();
    const std::vector<float> got = scaled.Draw();
    // The graph: the glass filter asks nothing of the source, so the scale does not move it into a space of its own.
    Prepared p(tree);
    GraphLayer& layer = *p.graph.SublayersOf(*p.graph.Roots()[0]->layerNode)[1];
    CHECK(layer.top->kind != NodeKind::Quad);
    CHECK_FALSE(layer.ownSpace);
    // The pixels: the glass is drawn (the frame differs from the bars and the colour alone) and smaller than the unscaled one:
    // a pixel of the unscaled capsule's end, 36 from its centre, is no longer under the capsule at 0.9 (32.4).
    int changed = 0;
    for (std::size_t i = 0; i < got.size(); ++i)
        if (got[i] != full[i]) ++changed;
    CHECK(changed > 0);
    const auto at = [&](const std::vector<float>& v, int x, int y, int c) { return v[4 * static_cast<std::size_t>(y * kField + x) + std::size_t(c)]; };
    CHECK(at(got, 64 + 36, 64, 0) == doctest::Approx(0.9).epsilon(0.01));   // the colour behind, untouched
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::maybe_concatenate: two affine transforms concatenate, so the MaskNode's QuadNode is not made (R2)") {
    Rig rig;
    if (!rig.Open()) return;
    Layer parent, child, inner;
    parent.SetBounds({0, 0, 100, 100});
    parent.SetPosition(64, 64);
    parent.SetTransform(Scale(0.5));
    child.SetBounds({0, 0, 40, 40});
    child.SetPosition(50, 50);
    child.SetTransform(Scale(0.9));
    child.SetBackgroundColor(1, 0, 0, 1);
    child.SetMasksToBounds(true);
    child.SetCornerRadius(6);
    inner.SetBounds({0, 0, 10, 10});
    inner.SetPosition(20, 20);
    inner.SetBackgroundColor(0, 1, 0, 1);
    child.AddSublayer(&inner);   // a sublayer: the clip is looked at (a rectangle of its own would be cut by the bounds)
    parent.AddSublayer(&child);
    rig.layers.SetRoot(&parent);
    SUBCASE("the mask (a clip as an image) is the top node: no QuadNode around it") {
        Prepared p(rig);
        GraphLayer& childLayer = *p.graph.SublayersOf(*p.graph.Roots()[0]->layerNode)[0];
        CHECK(childLayer.top->kind != NodeKind::Quad);
    }
    SUBCASE("two projective matrices do not (the gate returns 0): the QuadNode is a seam") {
        parent.SetTransform({1, 0, 0, 0.001, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
        child.SetTransform({1, 0, 0, 0.002, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
        CHECK_THROWS_WITH_AS(Prepared {rig}, doctest::Contains("maybe_concatenate"), std::logic_error);
    }
    SUBCASE("a matrix the predicates accept does not: m[11] is free to mat4_is_fixed_z_with_z_translate") {
        parent.SetTransform({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0.001, 0, 0, 0, 1});
        child.SetTransform({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0.002, 0, 0, 0, 1});
        CHECK_NOTHROW(Prepared {rig});
    }
    SUBCASE("a matrix mat4_is_affine_with_z_translate accepts does not: the translation z is free") {
        parent.SetTransform({1, 0, 0, 0.001, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
        child.SetTransform({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 3, 4, 7, 1});
        CHECK_NOTHROW(Prepared {rig});
    }
}

TEST_CASE("Render::Graph: a filter that does not commute with the opacity makes the layer a group (L flag 0x40000000)") {
    Rig rig;
    if (!rig.Open()) return;
    Layer a;
    a.SetBounds({0, 0, 40, 40});
    a.SetPosition(64, 64);
    a.SetBackgroundColor(1, 0, 0, 1);
    a.SetOpacity(0.5f);
    a.SetAllowsGroupOpacity(true);
    // A premultiplied matrix that scales alpha: not an alpha identity, so it does not commute with the opacity.
    auto scales = Filter::Make(Filter::kColorMatrix);
    scales->values.set_numbers("inputColorMatrix", {1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0.5, 0});
    scales->values.set_numbers("inputPremultipliedValues", {1});
    SUBCASE("it does not commute: the group, the opacity on its CombineNode above the filter") {
        a.SetFilters({scales});
        rig.layers.SetRoot(&a);
        Prepared p(rig);
        GraphLayer& layer = *p.graph.Roots()[0];
        CHECK((layer.flags & kNotOpacityCommutative) != 0);
        CHECK((layer.flags & kGroup) != 0);
        CHECK((layer.groupFlags & 0x400000) != 0);
        REQUIRE(layer.top->kind == NodeKind::Combine);
        const std::uint64_t c = layer.top->state.colour;
        CHECK(c != 0x3C003C003C003C00ull);
        CHECK((c & 0xFFFF) == ((c >> 48) & 0xFFFF));
        CHECK(layer.top->sources[0]->state.colour == 0x3C003C003C003C00ull);
        CHECK(layer.top->sources[0]->kind == NodeKind::Filter);
    }
    SUBCASE("a matrix that is an alpha identity commutes: no group, the opacity below the filter") {
        auto invert = Filter::Make(Filter::kColorInvert);
        a.SetFilters({invert});
        rig.layers.SetRoot(&a);
        Prepared p(rig);
        GraphLayer& layer = *p.graph.Roots()[0];
        CHECK((layer.flags & kNotOpacityCommutative) == 0);
        CHECK((layer.flags & kGroup) == 0);
    }
}
