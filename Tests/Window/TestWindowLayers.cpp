// Window::WindowLayers, the window's frame as layers of the tree: the root's background colour, the title bar's material and separator, the title and the traffic lights as contents.
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Window/WindowRenderer.h>
#include <Glassier/Window/Metrics.h>
#include <Glassier/Window/Title.h>
#include <Glassier/Window/TitleBarMaterial.h>
#include <Glassier/Window/WindowLayers.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier;

namespace {

int Level(float v) { return static_cast<int>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); }

// A window of layers over a destination of its own: the layers of `state`, drawn, waited for and read back.
struct Rig {
    std::shared_ptr<Platform::GpuDevice> device;
    std::unique_ptr<Platform::WindowRenderer> window;
    std::unique_ptr<Window::WindowLayers> layers;
    int widthPx = 0, heightPx = 0;

    bool Open(double widthPt, double heightPt, double scale) {
        std::string error;
        device = Platform::GpuDevice::Create(nullptr, &error);
        if (!device) {
            Unverified() << "NOT VERIFIED: " << "no GPU device (" << error << ")\n";
            return false;
        }
        window = Platform::WindowRenderer::Create(device, &error);
        if (!window) {
            Unverified() << "NOT VERIFIED: " << "the window renderer (" << error << ")" << "\n";
            return false;
        }
        widthPx = static_cast<int>(widthPt * scale + 0.5);
        heightPx = static_cast<int>(heightPt * scale + 0.5);
        REQUIRE_MESSAGE(window->Resize(widthPx, heightPx, &error), error);
        window->SetDeviceScale(scale);
        layers = std::make_unique<Window::WindowLayers>(window->Context());
        return true;
    }
    Window::WindowLayerState State(double widthPt, double heightPt, double scale, bool active, bool dark) const {
        Window::WindowLayerState state;
        state.sizePt = {widthPt, heightPt};
        state.scale = scale;
        state.active = active;
        state.dark = dark;
        return state;
    }
    Platform::WindowRenderer::Drawn Frame(const Window::WindowLayerState& state, double time = 0.0) {
        layers->Update(window->Layers(), state);
        Platform::WindowRenderer::Drawn drawn;
        std::string error;
        REQUIRE_MESSAGE(window->Draw(time, &drawn, &error), error);
        REQUIRE_MESSAGE(window->Context().Wait(&error), error);
        return drawn;
    }
    Image Read() {
        Image image;
        std::string error;
        REQUIRE_MESSAGE(window->ReadBack(image, &error), error);
        return image;
    }
};

} // namespace

TEST_CASE("the window's layers: the frame is the root's background colour") {
    Rig rig;
    if (!rig.Open(200, 180, 1.0)) return;
    for (const bool dark : {false, true}) {
        // The root fill under the Solarium remap: 255 in Aqua, 30 in DarkAqua (CoreUI WindowFrameLayer.md).
        const int want = dark ? 30 : 255;
        rig.Frame(rig.State(200, 180, 1.0, true, dark), dark ? 1.0 : 0.0);
        const Image image = rig.Read();
        for (const auto& [x, y] : {std::pair{100, 100}, {3, 170}, {197, 60}, {0, 179}}) {
            const float* p = image.Pixel(x, y);
            INFO("dark " << dark << " pixel (" << x << ", " << y << ")");
            CHECK(Level(p[0]) == want);
            CHECK(Level(p[1]) == want);
            CHECK(Level(p[2]) == want);
            CHECK(Level(p[3]) == 255);
        }
        const Render::LayerFields& root = rig.layers->Root().Fields();
        CHECK(Level(root.backgroundColor[0]) == want);
        CHECK(Level(root.backgroundColor[3]) == 255);
        CHECK(root.opacity == 255);
    }
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("the title bar: the fill at opacity 0.8 over the window colour when active, alone when inactive") {
    Rig rig;
    if (!rig.Open(200, 180, 1.0)) return;
    struct Row {
        bool active, dark;
        int want;
    };
    // Active: fill * 0.8 + window * 0.2 (253 and 255, 60 and 30); inactive: the fill, 240 and 40.
    for (const Row& row : {Row{true, false, 253}, Row{false, false, 240}, Row{true, true, 54}, Row{false, true, 40}}) {
        rig.Frame(rig.State(200, 180, 1.0, row.active, row.dark));
        const Image image = rig.Read();
        INFO("active " << row.active << " dark " << row.dark);
        CHECK(Level(image.Pixel(100, 10)[0]) == row.want);
        CHECK(Level(image.Pixel(100, 10)[3]) == 255);
        // Below the bar the window colour, its row 32 first.
        CHECK(Level(image.Pixel(100, 32)[0]) == (row.dark ? 30 : 255));
    }
}

TEST_CASE("the title separator: plusD of 217 over the background in Aqua") {
    for (const double scale : {1.0, 2.0}) {
        Rig rig;
        if (!rig.Open(200, 180, scale)) return;
        const int bar = static_cast<int>(std::lround(32 * scale));
        for (const bool active : {true, false}) {
            rig.Frame(rig.State(200, 180, scale, active, false));
            const Image image = rig.Read();
            // The bar's own colour D (253 active, 240 inactive): plusDarker of the image's rows, 217 and at 2x 242 below it, so D - 38 on
            // the upper row and at 2x D - 13 on the lower.
            const int d = active ? 253 : 240;
            INFO("scale " << scale << " active " << active);
            if (scale == 1.0) {
                CHECK(Level(image.Pixel(100, bar - 1)[0]) == std::max(0, d + 217 - 255));
            } else {
                CHECK(Level(image.Pixel(100, bar - 2)[0]) == std::max(0, d + 217 - 255));
                CHECK(Level(image.Pixel(100, bar - 1)[0]) == std::max(0, d + 242 - 255));
            }
            // The line covers x 0 to w: the layer's frame starts at -1 point and the bar clips it.
            CHECK(Level(image.Pixel(0, bar - 1)[0]) == Level(image.Pixel(100, bar - 1)[0]));
            CHECK(Level(image.Pixel(rig.widthPx - 1, bar - 1)[0]) == Level(image.Pixel(100, bar - 1)[0]));
            // Over the row above it, the material.
            CHECK(Level(image.Pixel(100, bar - 1 - static_cast<int>(scale))[0]) == d);
        }
    }
}

TEST_CASE("the title separator: normal black in DarkAqua") {
    for (const double scale : {1.0, 2.0}) {
        Rig rig;
        if (!rig.Open(200, 180, scale)) return;
        const int bar = static_cast<int>(std::lround(32 * scale));
        rig.Frame(rig.State(200, 180, scale, true, true));
        const Image image = rig.Read();
        INFO("scale " << scale);
        // Black at alpha 255 over the bar's 54; at 2x the second row has alpha 64 (the image's rows 255 then 64, top first).
        if (scale == 1.0) {
            CHECK(Level(image.Pixel(100, bar - 1)[0]) == 0);
        } else {
            CHECK(Level(image.Pixel(100, bar - 2)[0]) == 0);
            CHECK(Level(image.Pixel(100, bar - 1)[0]) == std::lround(54.0 * (1.0 - 64.0 / 255.0)));
        }
    }
}

TEST_CASE("the title: one upload per change, none on an unchanged frame") {
    const std::filesystem::path font = AssetFile(Asset::SystemFont({}));
    if (font.empty()) {
        Unverified() << "NOT VERIFIED: " << "Assets/System/Library/Fonts/SFNS.ttf is absent" << "\n";
        return;
    }
    std::string error;
    std::unique_ptr<Window::TitleRenderer> renderer = Window::TitleRenderer::Create(font, &error);
    REQUIRE_MESSAGE(renderer != nullptr, error);
    Rig rig;
    if (!rig.Open(300, 180, 1.0)) return;
    Window::WindowLayerState state = rig.State(300, 180, 1.0, true, false);
    state.title = "A window";
    state.titleRenderer = renderer.get();
    CHECK(rig.Frame(state).drew);
    const int first = rig.layers->UploadCount();
    CHECK(first >= 1);
    // The same frame again: nothing uploaded, nothing drawn.
    CHECK_FALSE(rig.Frame(state, 0.5).drew);
    CHECK(rig.layers->UploadCount() == first);
    // A new width re-clips the line and uploads nothing.
    rig.window->Resize(260, 180, &error);
    state.sizePt = {260, 180};
    CHECK(rig.Frame(state, 1.0).drew);
    CHECK(rig.layers->UploadCount() == first);
    // A new title uploads the title alone; a new appearance, the title and the separator (the traffic lights too, with assets).
    state.title = "Another title";
    rig.Frame(state, 2.0);
    CHECK(rig.layers->UploadCount() == first + 1);
    state.dark = true;
    rig.Frame(state, 3.0);
    CHECK(rig.layers->UploadCount() == first + 3);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("the title bar's backdrop over anything but the flat window colour is an open seam, R8") {
    Rig rig;
    if (!rig.Open(200, 180, 1.0)) return;
    Window::WindowLayerState state = rig.State(200, 180, 1.0, true, false);
    state.titleBarBacksContent = true;
    CHECK_THROWS_WITH_AS(rig.layers->Update(rig.window->Layers(), state), doctest::Contains("NOT VERIFIED: the title bar's backdrop"),
                         std::logic_error);
}

TEST_CASE("the window's layers are in points, the window renderer's device scale the backing scale (R15)") {
    Rig rig;
    if (!rig.Open(200, 180, 2.0)) return;
    CHECK(rig.window->DeviceScale() == 2.0);
    rig.Frame(rig.State(200, 180, 2.0, true, false));
    const Render::LayerFields& root = rig.layers->Root().Fields();
    CHECK(root.bounds.w == 200.0);
    CHECK(root.bounds.h == 180.0);
    CHECK(rig.layers->Content().Fields().bounds.w == 200.0);
    const Image image = rig.Read();
    CHECK(image.width == 400);
    CHECK(image.height == 360);
}

TEST_CASE("the window's layers: a second frame of the same state at scale 2 keeps every pixel") {
    const std::filesystem::path assets = AssetRoot();
    if (assets.empty()) {
        Unverified() << "NOT VERIFIED: " << "Assets is absent" << "\n";
        return;
    }
    Rig rig;
    if (!rig.Open(480, 300, 2.0)) return;
    std::string error;
    Window::TrafficLightAssets lights;
    REQUIRE_MESSAGE(Window::LoadTrafficLightAssets(assets.wstring(), Appearance::Light, 2.0, &lights, &error), error);
    const std::unique_ptr<Window::TitleRenderer> titles = Window::TitleRenderer::Create(Asset::SystemFont(assets), &error);
    REQUIRE_MESSAGE(titles != nullptr, error);
    Window::WindowLayerState state = rig.State(480, 300, 2.0, true, false);
    state.title = "A window";
    state.titleRenderer = titles.get();
    state.lightAssets = &lights;
    rig.Frame(state);
    const Image first = rig.Read();
    rig.Frame(state, 1.0);
    CHECK(first.rgba == rig.Read().rgba);
}

TEST_CASE("the window's layers: a button's picture is over the bar at its own place, and its transform is about the button's centre") {
    Rig rig;
    if (!rig.Open(200, 180, 1.0)) return;
    // Opaque red bodies the size of the button's bitmap: where the bar turns red is where the button is.
    Window::TrafficLightAssets lights;
    const auto solid = [](int side) {
        Image image = Image::Make(side, side);
        for (std::size_t i = 0; i < image.rgba.size(); i += 4) image.rgba[i] = image.rgba[i + 3] = 1.0f;
        return image;
    };
    for (Image& image : lights.active) image = solid(22);
    lights.inactive = solid(22);
    Window::WindowLayerState state = rig.State(200, 180, 1.0, true, false);
    state.lightAssets = &lights;
    std::array<Window::TrafficLightVisual, 3> buttons {};
    state.lights = std::pair{Window::TrafficLightWindowState{}, buttons};
    rig.Frame(state);
    const auto red = [](const Image& image, int x, int y) { return Level(image.Pixel(x, y)[0]) == 255 && Level(image.Pixel(x, y)[1]) == 0; };
    const Rect close = Window::TrafficLightBitmapRectsPx(1.0)[0], zoom = Window::TrafficLightBitmapRectsPx(1.0)[2];
    const int left = static_cast<int>(close.x), right = static_cast<int>(zoom.x + zoom.width), middle = static_cast<int>(close.y) + 11;
    const Image rest = rig.Read();
    CHECK(red(rest, left, middle));
    CHECK_FALSE(red(rest, left - 1, middle));
    CHECK(red(rest, right - 1, middle));
    CHECK_FALSE(red(rest, right, middle));
    // The zoom button at half its size: 11 wide about the same centre.
    buttons[2].transform.scaleX = buttons[2].transform.scaleY = 0.5;
    state.lights->second = buttons;
    rig.Frame(state, 1.0);
    const Image half = rig.Read();
    CHECK(red(half, right - 11, middle));
    CHECK(red(half, right - 7, middle));
    CHECK_FALSE(red(half, right - 5, middle));
}

// Notes/AppKit/FullScreen.md: the title bar is in a companion window parked above the screen, so the window is the window colour edge to edge;
// revealed, it is the bar's material over the top 32 points, following the active state, without the separator.
TEST_CASE("the window's layers in full screen: the window colour up to the top row, the shown bar without its separator") {
    for (const double scale : {1.0, 2.0}) {
        Rig rig;
        if (!rig.Open(200, 180, scale)) return;
        const int bar = static_cast<int>(std::lround(32 * scale));
        for (const bool dark : {false, true})
            for (const bool active : {true, false}) {
                Window::WindowLayerState state = rig.State(200, 180, scale, active, dark);
                state.fullScreen = true;
                rig.Frame(state);
                const Image hidden = rig.Read();
                const int window = dark ? 30 : 255;
                INFO("scale " << scale << " dark " << dark << " active " << active);
                for (const auto& [x, y] : {std::pair{0, 0}, {rig.widthPx - 1, 0}, {100, 0}, {100, bar - 1}, {0, rig.heightPx - 1}}) {
                    CHECK(Level(hidden.Pixel(x, y)[0]) == window);
                    CHECK(Level(hidden.Pixel(x, y)[3]) == 255);
                }
                state.titleBarShown = true;
                rig.Frame(state);
                const Image shown = rig.Read();
                const int material = active ? (dark ? 54 : 253) : (dark ? 40 : 240);
                CHECK(Level(shown.Pixel(100, 0)[0]) == material);
                CHECK(Level(shown.Pixel(100, bar - 1)[0]) == material);
                CHECK(Level(shown.Pixel(100, bar)[0]) == window);
            }
    }
}
