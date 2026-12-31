#include <doctest/doctest.h>

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Filter.h>
#include <Glassier/Render/Frame.h>
#include <Glassier/Render/Layer.h>
#include "Render/Renderer.h"
#include "Render/Update.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <memory>
#include <span>
#include <string>
#include <vector>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Render;

namespace {

constexpr int kSide = 64;
constexpr Bounds kAll {0, 0, kSide, kSide};

void Place(Layer& l, double x, double y, double w, double h, float r, float g, float b, float a = 1.0f) {
    l.SetBounds({0, 0, w, h});
    l.SetPosition(x + w * 0.5, y + h * 0.5);
    l.SetBackgroundColor(r, g, b, a);
}

struct Rig {
    std::unique_ptr<Context> context;
    Surface* destination = nullptr;
    std::unique_ptr<Renderer> renderer;
    LayerContext layers;

    bool Open() {
        std::string error;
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
    std::vector<float> Draw() {
        layers.Commit();
        Update update(kAll, 1);
        update.AddContext(layers);
        update.AddedAllContexts();
        std::string error;
        const bool rendered = renderer->Render(update, &error);
        REQUIRE_MESSAGE(rendered, error);
        REQUIRE_MESSAGE(context->Wait(&error), error);
        std::vector<float> got;
        REQUIRE_MESSAGE(context->ReadBack(destination, 0, kAll, got, &error), error);
        return got;
    }
};

const float* PixelAt(const std::vector<float>& got, int x, int y) {
    return got.data() + (static_cast<std::size_t>(y) * kSide + x) * 4;
}

int Level(float v) {
    return static_cast<int>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
}

} // namespace

TEST_CASE("Render::Compositing: compositingFilter plusD: blend 26 into the target") {
    Rig rig;
    if (!rig.Open()) return;
    Layer root, plus;
    Place(root, 0, 0, kSide, kSide, 0.2f, 0.4f, 0.6f);
    const float gray = 217.0f / 255.0f;
    Place(plus, 10, 12, 30, 24, gray, gray, gray);
    plus.SetCompositingFilter(Filter::Make(Filter::kPlusD));
    root.AddSublayer(&plus);
    rig.layers.SetRoot(&root);
    const std::vector<float> got = rig.Draw();
    const float d[3] = {0.2f, 0.4f, 0.6f};
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const bool inside = x >= 10 && x < 40 && y >= 12 && y < 36;
            const float* p = PixelAt(got, x, y);
            for (int k = 0; k < 3; ++k) {
                // max(0, D + 217 - 255) inside the layer, the root's colour outside.
                const int want = inside ? std::max(0, Level(d[k]) + 217 - 255) : Level(d[k]);
                INFO("pixel (" << x << ", " << y << ") channel " << k);
                REQUIRE(std::abs(Level(p[k]) - want) <= 1);
            }
            CHECK(Level(p[3]) == 255);
        }
}

TEST_CASE("Render::Compositing: a plusD layer of opacity 0 marks nothing and draws nothing") {
    Rig rig;
    if (!rig.Open()) return;
    Layer root, plus;
    Place(root, 0, 0, kSide, kSide, 0.2f, 0.4f, 0.6f);
    Place(plus, 10, 12, 30, 24, 0.85f, 0.85f, 0.85f);
    plus.SetOpacity(0.0f);
    plus.SetCompositingFilter(Filter::Make(Filter::kPlusD));
    root.AddSublayer(&plus);
    rig.layers.SetRoot(&root);
    const std::vector<float> got = rig.Draw();
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const float* p = PixelAt(got, x, y);
            REQUIRE(Level(p[0]) == Level(0.2f));
            REQUIRE(Level(p[2]) == Level(0.6f));
        }
}

namespace {

// The vibrantColorMatrix CAFilter makeCAFilter makes, backdrop-aware.
std::shared_ptr<Filter> AwareFilter(const std::array<double, 20>& matrix) {
    auto f = Filter::Make(Filter::kVibrantColorMatrix);
    f->values.set_numbers("inputColorMatrix", std::vector<double>(matrix.begin(), matrix.end()));
    f->values.set_numbers("inputBackdropAware", {1.0});
    f->values.set_numbers("inputClampPreserveHue", {0.0});
    return f;
}

} // namespace

namespace {

float Eighths(int level) {
    return static_cast<float>(level) / 255.0f;
}

constexpr std::array<double, 20> kAwareMatrix = {0.9, 0, 0, 0, 0.05, 0, 0.8, 0, 0, 0.02, 0, 0, 0.7, 0, 0, 0, 0, 0, 1, 0};

} // namespace

TEST_CASE("Render::Compositing: a lone backdrop-aware vibrantColorMatrix outside a tint group: blend 42 over the implicit backdrop") {
    Rig rig;
    if (!rig.Open()) return;
    // A layer of the window's own target draws through blend 43 (the destination read in place, ImagingNode::render), which stays
    // a seam; inside a group the blend stays 42, the group's surface is the destination and the parent's pixels the backdrop.
    Layer root, group, aware;
    const float rootColor[3] = {Eighths(230), Eighths(26), Eighths(26)};
    const float groupColor[3] = {Eighths(51), Eighths(102), Eighths(153)};
    const float source[4] = {Eighths(128), Eighths(64), Eighths(32), 1.0f};
    Place(root, 0, 0, kSide, kSide, rootColor[0], rootColor[1], rootColor[2]);
    Place(group, 0, 0, kSide, kSide, groupColor[0], groupColor[1], groupColor[2]);
    group.SetCreatesCompositingGroup(true);
    Place(aware, 10, 12, 30, 24, source[0], source[1], source[2], source[3]);
    aware.SetFilters({AwareFilter(kAwareMatrix)});
    group.AddSublayer(&aware);
    root.AddSublayer(&group);
    rig.layers.SetRoot(&root);
    const std::vector<float> got = rig.Draw();
    // An opaque source leaves the matrix of the backdrop alone: 0.9 r + 0.05, 0.8 g + 0.02, 0.7 b of the root's colour, not the group's.
    const float want[3] = {0.9f * rootColor[0] + 0.05f, 0.8f * rootColor[1] + 0.02f, 0.7f * rootColor[2]};
    int worst = 0;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const bool inside = x >= 10 && x < 40 && y >= 12 && y < 36;
            const float* p = PixelAt(got, x, y);
            for (int k = 0; k < 3; ++k) {
                const int expected = Level(inside ? want[k] : groupColor[k]);
                worst = std::max(worst, std::abs(Level(p[k]) - expected));
            }
        }
    INFO("worst channel difference " << worst);
    CHECK(worst <= 1);
    CHECK(Level(PixelAt(got, 20, 20)[3]) == 255);
}
