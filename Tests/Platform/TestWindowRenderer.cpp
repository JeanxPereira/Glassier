// Platform::WindowRenderer: a window's destination, the swap's damage, the frame at the host's time and the hand-off of what changed.
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/GpuSurface.h>
#include <Glassier/Window/WindowRenderer.h>
#include <Glassier/Render/Layer.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include "../Unverified.h"

using namespace Glassier;
using Render::Layer;

namespace {

void Place(Layer& l, double x, double y, double w, double h, float r, float g, float b) {
    l.SetBounds({0, 0, w, h});
    l.SetPosition(x + w * 0.5, y + h * 0.5);
    l.SetBackgroundColor(r, g, b, 1.0f);
}

struct Scene {
    std::shared_ptr<Platform::GpuDevice> device;
    std::unique_ptr<Platform::WindowRenderer> window;
    Layer root, a, b;

    bool Open(int width, int height) {
        std::string error;
        device = Platform::GpuDevice::Create(nullptr, &error);
        if (!device) {
            Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
            return false;
        }
        window = Platform::WindowRenderer::Create(device, &error);
        if (!window) {
            Unverified() << "NOT VERIFIED: the window renderer (" << error << ")\n";
            return false;
        }
        REQUIRE_MESSAGE(window->Resize(width, height, &error), error);
        Build(width, height);
        return true;
    }
    void Build(int width, int height) {
        Place(root, 0, 0, width, height, 0.25f, 0.5f, 0.75f);
        Place(a, 10, 12, 20, 16, 1, 0, 0);
        Place(b, width - 30, height - 20, 18, 12, 0, 1, 0);
        if (root.Sublayers().empty()) {
            root.AddSublayer(&a);
            root.AddSublayer(&b);
        }
        window->Layers().SetRoot(&root);
    }
    Platform::WindowRenderer::Drawn Frame(double time) {
        Platform::WindowRenderer::Drawn drawn;
        std::string error;
        REQUIRE_MESSAGE(window->Draw(time, &drawn, &error), error);
        REQUIRE_MESSAGE(window->Context().Wait(&error), error);
        return drawn;
    }
};

} // namespace

TEST_CASE("the window renderer: after Resize the read-back equals a first frame at that size") {
    Scene resized;
    if (!resized.Open(64, 48)) return;
    CHECK(resized.Frame(0.0).drew);
    // A new size: the root follows it and the whole destination is damage.
    std::string error;
    REQUIRE_MESSAGE(resized.window->Resize(96, 64, &error), error);
    resized.Build(96, 64);
    const Platform::WindowRenderer::Drawn drawn = resized.Frame(1.0);
    CHECK(drawn.drew);
    CHECK(drawn.presented.x == 0);
    CHECK(drawn.presented.y == 0);
    CHECK(drawn.presented.w == 96);
    CHECK(drawn.presented.h == 64);
    Image after;
    REQUIRE_MESSAGE(resized.window->ReadBack(after, &error), error);

    Scene fresh;
    REQUIRE(fresh.Open(96, 64));
    const Platform::WindowRenderer::Drawn first = fresh.Frame(0.0);
    CHECK(first.presented.w == 96);
    CHECK(first.presented.h == 64);
    Image expected;
    REQUIRE_MESSAGE(fresh.window->ReadBack(expected, &error), error);
    REQUIRE(after.width == expected.width);
    REQUIRE(after.rgba.size() == expected.rgba.size());
    CHECK(after.rgba == expected.rgba);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("the window renderer: a frame left by a path not read draws nothing, and the next one is whole") {
    Scene scene;
    if (!scene.Open(64, 48)) return;
    CHECK(scene.Frame(0.0).drew);
    // A shadow of square corners has no path here: the draw names it.
    const float black[4] = {0, 0, 0, 1};
    scene.a.SetShadowColor(black), scene.a.SetShadowRadius(1.0f), scene.a.SetShadowOpacity(1.0f), scene.a.SetShadowPathIsBounds(true);
    Platform::WindowRenderer::Drawn drawn;
    std::string error;
    for (int k = 1; k <= 2; ++k) {
        scene.a.SetPosition(20.0 + k, 20.0);
        CHECK_THROWS_AS(scene.window->Draw(k, &drawn, &error), std::logic_error);
    }
    scene.a.SetShadowOpacity(0.0f);
    const Platform::WindowRenderer::Drawn after = scene.Frame(3.0);
    CHECK(after.drew);
    CHECK(after.presented.w == 64);
    CHECK(after.presented.h == 48);
    Image kept, whole;
    REQUIRE_MESSAGE(scene.window->ReadBack(kept, &error), error);
    Scene fresh;
    REQUIRE(fresh.Open(64, 48));
    fresh.a.SetPosition(22.0, 20.0);
    fresh.Frame(0.0);
    REQUIRE_MESSAGE(fresh.window->ReadBack(whole, &error), error);
    CHECK(kept.rgba == whole.rgba);
}

TEST_CASE("the window renderer: an unchanged commit begins no frame and hands off nothing") {
    Scene s;
    if (!s.Open(64, 48)) return;
    CHECK(s.Frame(0.0).drew);
    const Render::Statistics before = s.window->Stats();
    const Platform::WindowRenderer::Drawn drawn = s.Frame(0.5);
    CHECK_FALSE(drawn.drew);
    CHECK(drawn.presented.w == 0);
    CHECK(drawn.presented.h == 0);
    CHECK(drawn.nextTime == std::numeric_limits<double>::infinity());
    const Render::Statistics after = s.window->Stats();
    CHECK(after.submits == before.submits);
    CHECK(after.passes == before.passes);
    CHECK(after.draws == before.draws);
    CHECK(after.memoryAllocations == before.memoryAllocations);
}

TEST_CASE("the window renderer: a moved layer hands off its old and new bounds only") {
    Scene s;
    if (!s.Open(128, 96)) return;
    s.Frame(0.0);
    s.a.SetPosition(60 + 10, 50 + 8);
    const Platform::WindowRenderer::Drawn drawn = s.Frame(1.0);
    REQUIRE(drawn.drew);
    // The layer was (10, 12, 20, 16) and is (60, 50, 20, 16): the bounds of the two.
    CHECK(drawn.presented.x == 10);
    CHECK(drawn.presented.y == 12);
    CHECK(drawn.presented.w == 70);
    CHECK(drawn.presented.h == 54);
    // And the buffer holds the moved layer.
    std::string error;
    Image image;
    REQUIRE_MESSAGE(s.window->ReadBack(image, &error), error);
    const float* moved = image.Pixel(65, 55);
    CHECK(std::lround(moved[0] * 255.0f) == 255);
    CHECK(std::lround(moved[1] * 255.0f) == 0);
    const float* left = image.Pixel(15, 15);
    CHECK(std::lround(left[0] * 255.0f) == 64);
}

TEST_CASE("the window renderer: a warmed frame allocates no memory") {
    Scene s;
    if (!s.Open(256, 192)) return;
    std::string error;
    auto tile = Platform::GpuSurface::Create(s.device, Platform::WindowRenderer::kTileWidth, Platform::WindowRenderer::kTileHeight, &error);
    REQUIRE_MESSAGE(tile != nullptr, error);
    const auto frame = [&](int k) {
        s.a.SetPosition(20 + (k % 7) * 9, 20 + (k % 5) * 7);
        const Platform::WindowRenderer::Drawn drawn = s.Frame(k * 0.016);
        REQUIRE(drawn.drew);
        REQUIRE_MESSAGE(s.window->HandOff(drawn.presented, *tile, &error), error);
        REQUIRE_MESSAGE(s.window->Context().Wait(&error), error);
    };
    for (int k = 0; k < 4; ++k) frame(k);
    const std::uint64_t warmed = s.window->Stats().memoryAllocations;
    for (int k = 4; k < 12; ++k) frame(k);
    CHECK(s.window->Stats().memoryAllocations == warmed);
    CHECK(Platform::GetValidationCounts().errors == 0);
}
