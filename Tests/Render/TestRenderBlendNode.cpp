#include <doctest/doctest.h>

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Filter.h>
#include <Glassier/Render/Frame.h>
#include "Render/Graph.h"
#include <Glassier/Render/Layer.h>
#include "Render/Renderer.h"
#include "Render/Update.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Render;

namespace {

constexpr int kWidth = 256, kHeight = 160;
constexpr Bounds kAll {0, 0, kWidth, kHeight};

void Place(Layer& l, double x, double y, double w, double h) {
    l.SetBounds({x, y, w, h});
    l.SetPosition(x + w * 0.5, y + h * 0.5);
}

std::shared_ptr<const Filter> Blur(double radius) {
    auto f = Filter::Make(Filter::kGaussianBlur);
    f->values.set_numbers("inputRadius", {radius});
    return f;
}

std::shared_ptr<const Filter> Multiply(float r, float g, float b, float a) {
    auto f = Filter::Make(Filter::kMultiplyColor);
    f->values.set_numbers("inputColor", {r, g, b, a});
    return f;
}

// root (a colour and three bars) < a layer over (64, 48, 128, 64) with background filters and a half-transparent colour
// (premultiplied, as Layer::SetBackgroundColor takes it).
struct BlendScene {
    Layer root, bars[3], layer;
    LayerContext layers;
    float colour[4] {0.1f, 0.2f, 0.4f, 0.5f};   // premultiplied

    explicit BlendScene(std::vector<std::shared_ptr<const Filter>> filters) {
        Place(root, 0, 0, kWidth, kHeight);
        root.SetBackgroundColor(0.9f, 0.85f, 0.7f, 1.0f);
        const float colours[3][3] {{0.8f, 0.1f, 0.1f}, {0.1f, 0.6f, 0.2f}, {0.1f, 0.2f, 0.9f}};
        for (int i = 0; i < 3; ++i) {
            Place(bars[i], 40 + 60 * i, 20 + 10 * i, 30, 120);
            bars[i].SetBackgroundColor(colours[i][0], colours[i][1], colours[i][2], 1.0f);
            root.AddSublayer(&bars[i]);
        }
        Place(layer, 64, 48, 128, 64);
        layer.SetBackgroundColor(colour[0], colour[1], colour[2], colour[3]);
        layer.SetBackgroundFilters(std::move(filters));
        root.AddSublayer(&layer);
        layers.SetRoot(&root);
    }
};

struct Prepared {
    Update update;
    Graph graph;
    GraphLayer* layer = nullptr;
    explicit Prepared(BlendScene& s) : update(kAll), graph(kAll) {
        s.layers.Commit();
        update.AddContext(s.layers);
        update.AddedAllContexts();
        graph.Prepare(update.Roots(), Region(kAll));
        layer = graph.SublayersOf(*graph.Roots()[0]->layerNode)[3];
    }
};

} // namespace

TEST_CASE("Render::BlendNode: a layer with background filters and nothing of its own is culled before the graph") {
    // add_background_filters_ grows only shapes the layer has: with none the Updater culls it (no BackdropNode either).
    BlendScene s({Multiply(0.5f, 0.5f, 0.5f, 1.0f)});
    s.layer.SetBackgroundColor(0.0f, 0.0f, 0.0f, 0.0f);
    s.layers.Commit();
    Update update(kAll);
    update.AddContext(s.layers);
    update.AddedAllContexts();
    Graph graph(kAll);
    graph.Prepare(update.Roots(), Region(kAll));
    CHECK(graph.SublayersOf(*graph.Roots()[0]->layerNode).size() == 3);
}

namespace {

struct GpuRig {
    std::string error;
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context;
    Surface* destination = nullptr;
    std::unique_ptr<Renderer> renderer;
    std::uint32_t seed = 0;
    std::vector<DrawRecord> draws;

    bool Make() {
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
    std::vector<float> Draw(LayerContext& layers) {
        layers.Commit();
        Update update(kAll, ++seed);
        update.AddContext(layers);
        update.AddedAllContexts();
        REQUIRE_MESSAGE(renderer->Render(update, &error), error);
        REQUIRE_MESSAGE(context->Wait(&error), error);
        draws = context->Draws();
        std::vector<float> got;
        REQUIRE_MESSAGE(context->ReadBack(destination, 0, kAll, got, &error), error);
        return got;
    }
};

bool Inside(int x, int y) { return x >= 64 && x < 192 && y >= 48 && y < 112; }

} // namespace

TEST_CASE("Render::BlendNode: the backdrop chain replaces the target, the layer is composed over it") {
    GpuRig rig;
    if (!rig.Make()) return;
    BlendScene s({Multiply(0.5f, 0.5f, 0.5f, 1.0f)});
    s.layer.RemoveFromSuperlayer();
    const std::vector<float> body = rig.Draw(s.layers);
    s.root.AddSublayer(&s.layer);
    const std::vector<float> got = rig.Draw(s.layers);
    float inside = 0.0f, outside = 0.0f;
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x)
            for (int k = 0; k < 4; ++k) {
                const std::size_t i = (std::size_t(y) * kWidth + x) * 4 + k;
                if (!Inside(x, y)) {
                    outside = std::max(outside, std::fabs(got[i] - body[i]));
                    continue;
                }
                // The multiplied backdrop (8-bit), then the colour source-over.
                const float backdrop = k == 3 ? body[i] : std::round(body[i] * 0.5f * 255.0f) / 255.0f;
                const float a = s.colour[3];
                const float want = s.colour[k] + backdrop * (1.0f - a);
                inside = std::max(inside, std::fabs(got[i] - want));
            }
    std::cout << "blend node (multiplyColor): inside worst " << inside * 255.0f << "/255, outside worst " << outside * 255.0f << "/255\n";
    CHECK(outside == 0.0f);
    CHECK(inside <= 1.0f / 255.0f + 1e-6f);
}

TEST_CASE("Render::BlendNode: a gaussianBlur background filter smooths what is beneath the layer and nothing else") {
    GpuRig rig;
    if (!rig.Make()) return;
    BlendScene s({});
    const std::vector<float> plain = rig.Draw(s.layers);
    s.layer.SetBackgroundFilters({Blur(8)});
    const std::vector<float> got = rig.Draw(s.layers);
    // The steepest change of red from a pixel to the next along the middle row, whose bars have hard sides.
    const auto steepest = [](const std::vector<float>& pixels) {
        float worst = 0.0f;
        for (int x = 65; x < 192; ++x) {
            const std::size_t i = (std::size_t(80) * kWidth + x) * 4;
            worst = std::max(worst, std::fabs(pixels[i] - pixels[i - 4]));
        }
        return worst;
    };
    CHECK(steepest(plain) > 0.2f);
    CHECK(steepest(got) < 0.05f);
    int outside = 0;
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x)
            for (int k = 0; k < 4 && !Inside(x, y); ++k) outside += got[(std::size_t(y) * kWidth + x) * 4 + k] != plain[(std::size_t(y) * kWidth + x) * 4 + k];
    CHECK(outside == 0);
}
