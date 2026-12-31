#include <doctest/doctest.h>

#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Material/SdfPadding.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/GlassTint.h>
#include <Glassier/Material/SdfElementGroup.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Filter.h>
#include "Render/Graph.h"
#include <Glassier/Render/Layer.h>
#include "Render/Renderer.h"
#include "Render/Update.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <vector>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Render;
namespace F = Glassier::Material::Filter;
namespace R = Glassier::Material::Recipe;

namespace {

constexpr int kWidth = 256, kHeight = 160;
constexpr Bounds kAll {0, 0, kWidth, kHeight};

void Place(Layer& l, double x, double y, double w, double h) {
    l.SetBounds({x, y, w, h});
    l.SetPosition(x + w * 0.5, y + h * 0.5);
}

// The vibrantColorMatrix CAFilter makeCAFilter makes (GraphicsFilter case 15): inputColorMatrix, inputBackdropAware,
// inputClamp unless infinite, inputClampPreserveHue.
std::shared_ptr<Filter> VibrantFilterOf(const Material::SdfEffect::VibrantColorMatrixFilter& m) {
    auto f = Filter::Make(Filter::kVibrantColorMatrix);
    f->values.set_numbers("inputColorMatrix", std::vector<double>(m.matrix.begin(), m.matrix.end()));
    f->values.set_numbers("inputBackdropAware", {m.backdropAware ? 1.0 : 0.0});
    if (m.clamp) f->values.set_numbers("inputClamp", {double(*m.clamp)});
    f->values.set_numbers("inputClampPreserveHue", {m.clampPreservesHue ? 1.0 : 0.0});
    return f;
}

// An element's rectangle on the target.
struct Shape {
    double x, y, w, h;
};

// root (a colour and three bars) < the highlight's CASDFLayer (effect 8, its vibrantColorMatrix) over the shapes' union <
// (with `subset`, the plain layer SwiftUI's makeSDFSubset puts between <) the elements, capsules.
struct HighlightScene {
    R::ResolvedGlass glass;
    Components::GlassHighlightLayer highlight;
    Layer root, bars[3], h, subset, elements[2];
    std::vector<Shape> shapes;
    LayerContext layers;
    double x, y, w, hh;

    HighlightScene(bool dark, std::vector<Shape> list, bool withSubset = false) : shapes(std::move(list)) {
        x = shapes[0].x, y = shapes[0].y;
        double right = shapes[0].x + shapes[0].w, bottom = shapes[0].y + shapes[0].h;
        for (const Shape& e : shapes) {
            x = std::min(x, e.x), y = std::min(y, e.y);
            right = std::max(right, e.x + e.w), bottom = std::max(bottom, e.y + e.h);
        }
        w = right - x, hh = bottom - y;
        R::GlassConfiguration configuration;
        configuration.Width = w;
        configuration.Height = hh;
        configuration.Appearance = dark ? R::GlassAppearance::Dark : R::GlassAppearance::Light;
        glass = R::ResolveGlass(configuration);
        highlight = Components::GlassHighlightLayerOf(glass);

        Place(root, 0, 0, kWidth, kHeight);
        root.SetBackgroundColor(0.9f, 0.85f, 0.7f, 1.0f);
        const float colours[3][3] {{0.8f, 0.1f, 0.1f}, {0.1f, 0.6f, 0.2f}, {0.1f, 0.2f, 0.9f}};
        for (int i = 0; i < 3; ++i) {
            Place(bars[i], 40 + 60 * i, 20 + 10 * i, 30, 120);
            bars[i].SetBackgroundColor(colours[i][0], colours[i][1], colours[i][2], 1.0f);
            root.AddSublayer(&bars[i]);
        }
        Place(h, x, y, w, hh);
        h.SetSdfLayer(highlight.sdf);
        h.SetFilters({VibrantFilterOf(highlight.filter)});
        Layer& holder = withSubset ? subset : h;
        if (withSubset) {
            Place(subset, x, y, w, hh);
            h.AddSublayer(&subset);
        }
        for (std::size_t i = 0; i < shapes.size(); ++i) {
            const Shape& e = shapes[i];
            Layer& l = elements[i];
            l.SetBounds({0, 0, e.w, e.h});
            l.SetPosition(e.x + e.w * 0.5, e.y + e.h * 0.5);
            l.SetCornerRadius(glass.Shape.CornerRadius);
            l.SetCornerCurve(static_cast<std::uint8_t>(glass.Shape.CornerCurve));
            SdfElement element;
            element.gradientOvalization = glass.Shape.Ovalization;
            l.SetSdfElement(element);
            holder.AddSublayer(&l);
        }
        root.AddSublayer(&h);
        layers.SetRoot(&root);
    }
};

const std::vector<Shape> kLone {{68, 58, 120, 44}};
const std::vector<Shape> kContainer {{40, 58, 96, 44}, {144, 58, 44, 44}};

// The highlight layer as the graph prepares it (no GPU).
std::uint64_t HighlightFlags(HighlightScene& s) {
    s.layers.Commit();
    Update update(kAll);
    update.AddContext(s.layers);
    update.AddedAllContexts();
    Graph graph(kAll);
    graph.Prepare(update.Roots(), Region(kAll));
    GraphLayer& h = *graph.SublayersOf(*graph.Roots()[0]->layerNode)[3];
    graph.SublayersOf(*h.layerNode);
    return h.flags;
}

struct Rig {
    std::string error;
    std::unique_ptr<Context> context;
    Surface* destination = nullptr;
    std::unique_ptr<Renderer> renderer;
    std::uint32_t seed = 0;

    bool Open() {
        const std::shared_ptr<Platform::GpuDevice> gpu = Platform::GpuDevice::Create(nullptr, &error);
        if (!gpu) {
            Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
            return false;
        }
        context = Context::Create(gpu, &error);
        REQUIRE_MESSAGE(context != nullptr, error);
        SurfaceProperties properties;
        properties.format = PixelFormat::Bgra8Unorm;
        destination = context->CreateSurface(kAll, kExactSize | kPersistent | 0xF, properties, "destination", &error);
        REQUIRE_MESSAGE(destination != nullptr, error);
        renderer = Renderer::Create(*context);
        renderer->SetDestination(destination);
        return true;
    }
    std::vector<float> Draw(LayerContext& layers) {
        layers.Commit();
        Update update(kAll, ++seed);
        update.AddContext(layers);
        update.AddedAllContexts();
        REQUIRE_MESSAGE(renderer->Render(update, &error), error);
        REQUIRE_MESSAGE(context->Wait(&error), error);
        std::vector<float> got;
        REQUIRE_MESSAGE(context->ReadBack(destination, 0, kAll, got, &error), error);
        return got;
    }
};

// The pixels that differ between the two by more than `step`, inside each of `shapes` grown by `margin`, and outside them all.
struct Changed {
    std::vector<int> inside;
    int outside = 0;
};
Changed ChangedBy(const std::vector<float>& before, const std::vector<float>& after, const std::vector<Shape>& shapes, double margin, float step = 0.0f) {
    Changed changed {std::vector<int>(shapes.size(), 0)};
    for (int py = 0; py < kHeight; ++py)
        for (int px = 0; px < kWidth; ++px) {
            const auto pixel = static_cast<std::size_t>((py * kWidth + px) * 4);
            float worst = 0.0f;
            for (std::size_t c = 0; c < 4; ++c) worst = std::max(worst, std::fabs(after[pixel + c] - before[pixel + c]));
            if (worst <= step) continue;
            bool within = false;
            for (std::size_t i = 0; i < shapes.size(); ++i) {
                const Shape& e = shapes[i];
                if (px + 1 <= e.x - margin || px >= e.x + e.w + margin || py + 1 <= e.y - margin || py >= e.y + e.h + margin) continue;
                ++changed.inside[i], within = true;
            }
            changed.outside += !within;
        }
    return changed;
}

std::vector<float> HighlightOnTree(bool dark, const std::vector<Shape>& shapes, bool withSubset) {
    CAPTURE(dark);
    CAPTURE(withSubset);
    Rig rig;
    if (!rig.Open()) return {};
    HighlightScene s(dark, shapes, withSubset);
    s.h.RemoveFromSuperlayer();
    const std::vector<float> body = rig.Draw(s.layers);
    s.root.AddSublayer(&s.h);
    const std::vector<float> lit = rig.Draw(s.layers);
    const F::SdfPadding padding = F::sdf_padding(s.highlight.sdf);
    const Changed changed = ChangedBy(body, lit, shapes, std::max(padding.inner, padding.outer) + 1.0);
    for (const int count : changed.inside) CHECK(count > 0);
    CHECK(changed.outside == 0);
    return lit;
}

} // namespace

TEST_CASE("Render::SdfEffects: a highlight layer has no FilterNode, blend 43, its record, and an SDFNode as its top node") {
    HighlightScene s(false, kLone);
    s.layers.Commit();
    Update update(kAll);
    update.AddContext(s.layers);
    update.AddedAllContexts();
    Graph graph(kAll);
    graph.Prepare(update.Roots(), Region(kAll));
    REQUIRE(graph.Roots().size() == 1);
    const std::vector<GraphLayer*>& under = graph.SublayersOf(*graph.Roots()[0]->layerNode);
    REQUIRE(under.size() == 4);
    GraphLayer& h = *under[3];
    CHECK((h.flags & (kSdfLayer | kNoFilters)) == (kSdfLayer | kNoFilters));
    CHECK((h.flags & kFilters) == 0);
    CHECK((h.flags & kGroup) == 0);
    CHECK(h.blend == 43);
    REQUIRE(h.blendRecord != nullptr);
    const auto compositing = Material::SdfEffect::PrepareCompositingVibrantColorMatrix(s.highlight.filter, 1.0f, Material::SdfEffect::kContextGamma);
    CHECK(std::memcmp(h.blendRecord, compositing.record.data(), sizeof(float) * 24) == 0);
    REQUIRE(h.top->kind == NodeKind::Sdf);
    CHECK(h.top->sources[0] == h.layerNode);
    CHECK((h.top->state.word & 0xFF) == 43);
    CHECK(h.top->state.blendRecord == h.blendRecord);
    graph.SublayersOf(*h.layerNode);
    CHECK(h.inlined != nullptr);
}

TEST_CASE("Render::SdfEffects: two filters, or a disabled filter, keep the FilterNode path") {
    HighlightScene s(false, kLone);
    auto vibrant = VibrantFilterOf(s.highlight.filter);
    vibrant->flags &= ~Filter::kEnabled;
    s.h.SetFilters({vibrant});
    s.layers.Commit();
    Update update(kAll);
    update.AddContext(s.layers);
    update.AddedAllContexts();
    Graph graph(kAll);
    graph.Prepare(update.Roots(), Region(kAll));
    GraphLayer& h = *graph.SublayersOf(*graph.Roots()[0]->layerNode)[3];
    CHECK((h.flags & kNoFilters) == 0);
    CHECK(h.blend == 3);
}

TEST_CASE("Render::SdfEffects: elements under a plain layer count as the SDF layer's own") {
    HighlightScene lone(false, kLone, true);
    CHECK((HighlightFlags(lone) & kSdfMultipleElements) == 0);
    HighlightScene two(false, kContainer, true);
    CHECK((HighlightFlags(two) & kSdfMultipleElements) != 0);
}

TEST_CASE("Render::SdfEffects: a highlight lights the edge of each of its shapes and nothing past them") {
    const std::vector<float> lone = HighlightOnTree(false, kLone, false);
    CHECK(HighlightOnTree(false, kLone, true) == lone);   // a plain layer between changes nothing
    HighlightOnTree(true, kLone, false);
    HighlightOnTree(false, kContainer, true);
    HighlightOnTree(true, kContainer, true);
}

TEST_CASE("Render::SdfEffects: two elements directly under the highlight layer keep its filter (more than one sublayer)") {
    HighlightScene s(false, kContainer, false);
    const std::uint64_t flags = HighlightFlags(s);
    CHECK((flags & kNoFilters) == 0);
    CHECK((flags & kSdfMultipleElements) != 0);
}

namespace {

// root (a colour and three bars) < the tint group (allowsGroupBlending, over the body) < "@0" the gradient's CASDFLayer
// (effect 3, its backdrop-aware vibrantColorMatrix) and "@1" the fill's (effect 2, compositingFilter destIn), each over a
// subset holding a copy of the element: a lone capsule tinted blue.
struct TintScene {
    Components::GlassShape shape;
    R::ResolvedGlass glass;
    Components::GlassTintLayers tint;
    Layer root, bars[3], group, gradient, gradientSubset, gradientElement, fill, fillSubset, fillElement;
    LayerContext layers;
    double x = 68, y = 58, w = 120, h = 44;

    TintScene() {
        shape.configuration.Width = w;
        shape.configuration.Height = h;
        shape.configuration.Tint = R::ResolvedSRGB(0.0f, 0.478f, 1.0f, 1.0f);
        std::vector<std::uint64_t> tags;
        const std::vector<std::optional<R::ResolvedColor>> tints {shape.configuration.Tint};
        shape.configuration.Tints = R::ContainerTintTable(tints, tags);
        shape.tintTags = tags[0];
        shape.x = x, shape.y = y;
        glass = R::ResolveGlass(shape.configuration);
        tint = Components::GlassTintLayersOf(glass, 0, Material::SdfEffect::GlassEffectLocalSmoothing());

        Place(root, 0, 0, kWidth, kHeight);
        root.SetBackgroundColor(0.9f, 0.85f, 0.7f, 1.0f);
        const float colours[3][3] {{0.8f, 0.1f, 0.1f}, {0.1f, 0.6f, 0.2f}, {0.1f, 0.2f, 0.9f}};
        for (int i = 0; i < 3; ++i) {
            Place(bars[i], 40 + 60 * i, 20 + 10 * i, 30, 120);
            bars[i].SetBackgroundColor(colours[i][0], colours[i][1], colours[i][2], 1.0f);
            root.AddSublayer(&bars[i]);
        }
        Place(group, 0, 0, kWidth, kHeight);
        group.SetAllowsGroupBlending(true);
        const auto shaped = [&](Layer& sdf, Layer& subset, Layer& element) {
            Place(sdf, x, y, w, h);
            Place(subset, x, y, w, h);
            element.SetBounds({0, 0, w, h});
            element.SetPosition(x + w * 0.5, y + h * 0.5);
            element.SetCornerRadius(glass.Shape.CornerRadius);
            element.SetCornerCurve(static_cast<std::uint8_t>(glass.Shape.CornerCurve));
            SdfElement e;
            e.gradientOvalization = glass.Shape.Ovalization;
            element.SetSdfElement(e);
            subset.AddSublayer(&element);
            sdf.AddSublayer(&subset);
            group.AddSublayer(&sdf);
        };
        gradient.SetName("@0");
        gradient.SetSdfLayer(tint.gradientSdf);
        gradient.SetSdfGradient(tint.gradient);
        gradient.SetFilters({VibrantFilterOf(tint.gradientFilter)});
        shaped(gradient, gradientSubset, gradientElement);
        fill.SetName("@1");
        fill.SetSdfLayer(tint.fillSdf);
        fill.SetCompositingFilter(Filter::Make(Filter::kDestIn));
        shaped(fill, fillSubset, fillElement);
        root.AddSublayer(&group);
        layers.SetRoot(&root);
    }
};

} // namespace

TEST_CASE("Render::SdfEffects: the tint group is a group with blend modes; its gradient has blend 42, its fill is a group under destIn") {
    TintScene s;
    s.layers.Commit();
    Update update(kAll);
    update.AddContext(s.layers);
    update.AddedAllContexts();
    Graph graph(kAll);
    graph.Prepare(update.Roots(), Region(kAll));
    GraphLayer& group = *graph.SublayersOf(*graph.Roots()[0]->layerNode)[3];
    CHECK((group.flags & kGroup) != 0);
    CHECK((group.groupFlags & kGroupBlendModes) != 0);
    const std::vector<GraphLayer*>& under = graph.SublayersOf(*group.layerNode);
    REQUIRE(under.size() == 2);
    GraphLayer& gradient = *under[0];
    GraphLayer& fill = *under[1];
    CHECK(gradient.blend == 42);
    CHECK((gradient.flags & kNoFilters) != 0);
    CHECK((gradient.flags & kGroup) == 0);
    CHECK(gradient.top->kind == NodeKind::Sdf);
    CHECK((gradient.top->state.word & 0xFF) == 42);
    CHECK(fill.blend == 8);
    CHECK((fill.flags & (kPendingBlend | kReadsDestination)) == (kPendingBlend | kReadsDestination));
    CHECK((fill.flags & kGroup) != 0);
    CHECK((fill.top->state.word & 0xFF) == 8);
}

TEST_CASE("Render::SdfEffects: a tint colours its shape and nothing past it") {
    Rig rig;
    if (!rig.Open()) return;
    TintScene s;
    s.group.RemoveFromSuperlayer();
    const std::vector<float> body = rig.Draw(s.layers);
    s.root.AddSublayer(&s.group);
    const std::vector<float> tinted = rig.Draw(s.layers);
    const Changed changed = ChangedBy(body, tinted, {{s.x, s.y, s.w, s.h}}, 1.0, 1.0f / 255.0f + 1e-6f);   // ten pixels out a ring departs by one step of 8 bits
    CHECK(changed.inside[0] > s.w * s.h / 2);
    CHECK(changed.outside == 0);
}
