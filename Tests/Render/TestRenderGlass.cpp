#include <doctest/doctest.h>

#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/SdfElementGroup.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Backdrop.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Filter.h>
#include "Render/Graph.h"
#include <Glassier/Render/Layer.h>
#include "Render/Renderer.h"
#include "Render/Tree.h"
#include "Render/Update.h"

#include <algorithm>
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

// A layer whose bounds are `r` in its parent's space under the identity: the position is the rectangle's centre.
void Place(Layer& l, double x, double y, double w, double h) {
    l.SetBounds({x, y, w, h});
    l.SetPosition(x + w * 0.5, y + h * 0.5);
}

// An element's rectangle on the target.
struct Shape {
    double x, y, w, h;
};

// root (a solid colour and three bars beneath the glass) < glass G (a backdrop layer over the elements' union, margin 16,
// the recipe's glassBackground with inputSourceSublayerName "sdf") < G's "sdf" (an Output SDF layer) < the elements,
// capsules.
struct GlassScene {
    R::ResolvedGlass glass;
    Layer root, bars[3], g, sdf, elements[2];
    std::vector<Shape> shapes;
    LayerContext layers;
    std::shared_ptr<Filter> background;
    double x, y, w, h;

    GlassScene(bool dark, std::vector<Shape> list) : shapes(std::move(list)) {
        x = shapes[0].x, y = shapes[0].y;
        double right = shapes[0].x + shapes[0].w, bottom = shapes[0].y + shapes[0].h;
        for (const Shape& e : shapes) {
            x = std::min(x, e.x), y = std::min(y, e.y);
            right = std::max(right, e.x + e.w), bottom = std::max(bottom, e.y + e.h);
        }
        w = right - x, h = bottom - y;
        R::GlassConfiguration configuration;
        configuration.Width = w;
        configuration.Height = h;
        configuration.Appearance = dark ? R::GlassAppearance::Dark : R::GlassAppearance::Light;
        glass = R::ResolveGlass(configuration);

        Place(root, 0, 0, kWidth, kHeight);
        root.SetBackgroundColor(0.9f, 0.85f, 0.7f, 1.0f);
        const float colours[3][3] {{0.8f, 0.1f, 0.1f}, {0.1f, 0.6f, 0.2f}, {0.1f, 0.2f, 0.9f}};
        for (int i = 0; i < 3; ++i) {
            Place(bars[i], 40 + 60 * i, 20 + 10 * i, 30, 120);
            bars[i].SetBackgroundColor(colours[i][0], colours[i][1], colours[i][2], 1.0f);
            root.AddSublayer(&bars[i]);
        }

        Place(g, x, y, w, h);
        BackdropRecord record;
        record.flags = BackdropRecord::kEnabled;
        record.marginWidth = 16.0f;
        g.SetBackdrop(record);
        background = Filter::Make(Filter::kGlassBackground);
        background->values = Components::GlassFilterKeys(glass.GlassBackground);
        background->SetSourceSublayerName("sdf");
        g.SetFilters({background});

        Place(sdf, x, y, w, h);
        sdf.SetName("sdf");
        sdf.SetSdfLayer(Components::GlassFieldLayerOf(glass));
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
            sdf.AddSublayer(&l);
        }
        g.AddSublayer(&sdf);
        layers.SetRoot(&root);
    }
};

struct Rig {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context;
    Surface* destination = nullptr;
    std::unique_ptr<Renderer> renderer;
    std::uint32_t seed = 0;

    bool Open() {
        std::string error;
        gpu = Platform::GpuDevice::Create(nullptr, &error);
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
    void Draw(LayerContext& layers) {
        layers.Commit();
        Update update(kAll, ++seed);
        update.AddContext(layers);
        update.AddedAllContexts();
        std::string error;
        REQUIRE_MESSAGE(renderer->Render(update, &error), error);
        REQUIRE_MESSAGE(context->Wait(&error), error);
    }
    std::vector<float> Read(const Surface* s, const Bounds& r) {
        std::string error;
        std::vector<float> got;
        REQUIRE_MESSAGE(context->ReadBack(s, 0, r, got, &error), error);
        return got;
    }
};

void GlassOnTree(bool dark, std::vector<Shape> shapes) {
    Rig rig;
    if (!rig.Open()) return;
    GlassScene s(dark, std::move(shapes));

    // The backdrop alone: the glass layer is not in the tree yet.
    rig.Draw(s.layers);
    const std::vector<float> body = rig.Read(rig.destination, kAll);

    s.root.AddSublayer(&s.g);
    rig.Draw(s.layers);
    const std::vector<float> composed = rig.Read(rig.destination, kAll);

    // The capture is the destination's region beneath the glass, bit for bit.
    const Handle* handle = s.layers.HandleOf(s.g);
    REQUIRE(handle != nullptr);
    REQUIRE(handle->node != nullptr);
    REQUIRE(static_cast<bool>(handle->node->backdrop));
    const BackdropBuffer* buffer = rig.renderer->Backdrops().Find(handle->node->backdrop.get());
    REQUIRE(buffer != nullptr);
    REQUIRE(buffer->capture != nullptr);
    REQUIRE(buffer->pyramid != nullptr);
    const Bounds region = buffer->capture->bounds;
    const std::vector<float> captured = rig.Read(buffer->capture, {0, 0, region.w, region.h});
    int capturedDiffer = 0;
    for (int py = 0; py < region.h; ++py)
        for (int px = 0; px < region.w; ++px)
            for (int c = 0; c < 4; ++c)
                if (captured[(py * region.w + px) * 4 + c] != body[((region.y + py) * kWidth + region.x + px) * 4 + c]) ++capturedDiffer;
    CHECK(capturedDiffer == 0);

    // The glass FilterNode's domain: the glass's DOD over the layer's bounds (GlassBackgroundDod), on the target.
    const F::Rect on = GlassBackgroundDod(*s.background, handle->node->layer->fields, {s.x, s.y, s.w, s.h});
    const Bounds dod = Material::SdfEffect::RasterRoundRect(on, Material::SdfEffect::kMetalRasterBias, false);

    // Outside it the destination is the backdrop, exactly; inside every shape the glass shows.
    int outside = 0;
    std::vector<int> lit(s.shapes.size(), 0);
    for (int py = 0; py < kHeight; ++py)
        for (int px = 0; px < kWidth; ++px) {
            const auto pixel = static_cast<std::size_t>((py * kWidth + px) * 4);
            const bool changed = !std::equal(composed.begin() + pixel, composed.begin() + pixel + 4, body.begin() + pixel);
            if (px < dod.x || px >= dod.x + dod.w || py < dod.y || py >= dod.y + dod.h) outside += changed;
            for (std::size_t i = 0; i < s.shapes.size(); ++i) {
                const Shape& e = s.shapes[i];
                if (px >= e.x && px < e.x + e.w && py >= e.y && py < e.y + e.h) lit[i] += changed;
            }
        }
    CHECK(outside == 0);
    for (std::size_t i = 0; i < s.shapes.size(); ++i) CHECK(lit[i] > s.shapes[i].w * s.shapes[i].h / 2);
}

} // namespace

TEST_CASE("Render::Glass: a glass captures exactly what is beneath it, shows in each of its shapes and leaves the rest alone") {
    for (const bool dark : {false, true}) {
        CAPTURE(dark);
        SUBCASE("a lone capsule") { GlassOnTree(dark, {{68, 58, 120, 44}}); }
        SUBCASE("a container of two") { GlassOnTree(dark, {{40, 58, 96, 44}, {144, 58, 44, 44}}); }
    }
}

TEST_CASE("Render::Glass: a glassForeground after the background takes the background's offscreen, a seam") {
    Rig rig;
    if (!rig.Open()) return;
    GlassScene s(false, {{68, 58, 120, 44}});
    auto foreground = Filter::Make(Filter::kGlassForeground);
    foreground->values = Components::GlassFilterKeys({{"inputEdgeOpacityStart", R::FilterInput::Kind::Double, {0.5}}});
    foreground->SetSourceSublayerName("sdf");
    s.g.SetFilters({s.background, foreground});
    s.root.AddSublayer(&s.g);
    s.layers.Commit();
    Update update(kAll, ++rig.seed);
    update.AddContext(s.layers);
    update.AddedAllContexts();
    std::string error;
    CHECK_THROWS_WITH_AS(rig.renderer->Render(update, &error), doctest::Contains("glassForeground over the offscreen"), std::logic_error);
}
