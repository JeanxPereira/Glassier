// The components' layers over a body on the tree: the glow under its clip, the card's clip, the partial frame at scale 2, the
// content's blur. The components' whole scenes are TestAppSceneHashes'.
#include <Glassier/Components/Button.h>
#include <Glassier/Components/GlassButtonLayers.h>
#include <Glassier/Components/GlassButtonScene.h>
#include <Glassier/Components/GlassEffectContainer.h>
#include <Glassier/Components/SearchField.h>
#include <Glassier/Components/SearchFieldLayers.h>
#include <Glassier/Components/Slider.h>
#include <Glassier/Components/SliderLayers.h>
#include <Glassier/Components/GlassContainerLayers.h>
#include <Glassier/Material/GlowTreeLayers.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Window/WindowRenderer.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <iostream>
#include <numbers>
#include "../Unverified.h"

using namespace Glassier;
namespace C = Glassier::Components;
namespace G = Glassier::Material::Glow;
namespace RT = Glassier::Runtime;

namespace {

constexpr Size kBody{240.0, 120.0};

// A window of layers: a coloured root with three bars, the component over them; and the same body as an Image.
struct Rig {
    std::shared_ptr<Platform::GpuDevice> device;
    std::unique_ptr<Platform::WindowRenderer> window;
    Render::Layer root, bars[3];
    double scale = 1.0;
    static constexpr Rect kBars[3] = {{20, 10, 60, 100}, {110, 30, 40, 60}, {170, 0, 30, 120}};
    static constexpr Color kColors[4] = {{0.8f, 0.82f, 0.85f, 1.0f}, {0.2f, 0.45f, 0.7f, 1.0f}, {0.75f, 0.3f, 0.25f, 1.0f}, {0.3f, 0.6f, 0.35f, 1.0f}};

    bool Open(double s) {
        std::string error;
        scale = s;
        device = Platform::GpuDevice::Create(nullptr, &error);
        if (device) window = Platform::WindowRenderer::Create(device, &error);
        if (!window) {
            Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
            return false;
        }
        REQUIRE_MESSAGE(window->Resize(static_cast<int>(kBody.width * s), static_cast<int>(kBody.height * s), &error), error);
        window->SetDeviceScale(s);
        C::SetLayerFrame(root, {0, 0, kBody.width, kBody.height});
        C::SetLayerFill(root, kColors[0], 1.0, 0.0);
        for (int i = 0; i < 3; ++i) {
            C::SetLayerFrame(bars[i], kBars[i]);
            C::SetLayerFill(bars[i], kColors[i + 1], 1.0, 0.0);
            root.AddSublayer(&bars[i]);
        }
        window->Layers().SetRoot(&root);
        return true;
    }
    Image Body() const {
        Image image = Image::Make(static_cast<int>(kBody.width * scale), static_cast<int>(kBody.height * scale));
        for (int y = 0; y < image.height; ++y)
            for (int x = 0; x < image.width; ++x) {
                int c = 0;
                for (int i = 0; i < 3; ++i) {
                    const Rect& r = kBars[i];
                    if (x >= r.x * scale && x < (r.x + r.width) * scale && y >= r.y * scale && y < (r.y + r.height) * scale) c = i + 1;
                }
                float* p = image.Pixel(x, y);
                p[0] = kColors[c].r, p[1] = kColors[c].g, p[2] = kColors[c].b, p[3] = 1.0f;
            }
        return image;
    }
    Platform::WindowRenderer::Drawn Draw() {
        std::string error;
        Platform::WindowRenderer::Drawn drawn;
        REQUIRE_MESSAGE(window->Draw(0.0, &drawn, &error), error);
        REQUIRE_MESSAGE(window->Context().Wait(&error), error);
        return drawn;
    }
    Image Read() {
        std::string error;
        Image got;
        REQUIRE_MESSAGE(window->ReadBack(got, &error), error);
        return got;
    }
};

// The worst channel difference in 1/255 and how many pixels pass `over`; the place of the worst.
struct Apart {
    double worst = 0.0;
    int over = 0, x = 0, y = 0, changed = 0;
};
Apart Compare(const Image& got, const Image& want, const Image& body, double over) {
    Apart a;
    for (int y = 0; y < want.height; ++y)
        for (int x = 0; x < want.width; ++x) {
            double d = 0.0, c = 0.0;
            for (int k = 0; k < 4; ++k) {
                d = std::max(d, std::abs(static_cast<double>(got.Pixel(x, y)[k]) - std::clamp(want.Pixel(x, y)[k], 0.0f, 1.0f)) * 255.0);
                c = std::max(c, std::abs(static_cast<double>(got.Pixel(x, y)[k]) - body.Pixel(x, y)[k]) * 255.0);
            }
            if (d > a.worst) a.worst = d, a.x = x, a.y = y;
            if (d > over) ++a.over;
            if (c > 2.0) ++a.changed;
        }
    return a;
}

} // namespace

TEST_CASE("component layers: the glow stays inside its clip, and the little one is brightest under the pointer") {
    for (const double scale : {1.0, 2.0})
        for (const bool dark : {false, true}) {
            CAPTURE(scale);
            CAPTURE(dark);
            Rig rig;
            if (!rig.Open(scale)) return;
            G::GlowValues values;
            values.littleOpacity = 0.4;
            values.radius = 66.0, values.x = 40.0, values.y = 20.0, values.scale = 1.0;
            const Rect frame{60, 38, 120, 44};
            G::GlowTreeLayers glow;
            glow.Update(values, dark, frame, 22.0, scale);
            rig.root.AddSublayer(&glow.Root());
            rig.Draw();
            const Image little = rig.Read(), body = rig.Body();
            values.bigOpacity = 0.375;
            glow.Update(values, dark, frame, 22.0, scale);
            rig.Draw();
            const Image both = rig.Read();
            int outside = 0;
            for (int y = 0; y < both.height; ++y)
                for (int x = 0; x < both.width; ++x) {
                    const double dx = std::max(std::abs((x + 0.5) / scale - 120.0) - 38.0, 0.0), dy = std::abs((y + 0.5) / scale - 60.0);
                    if (std::hypot(dx, dy) < 23.0) continue;
                    for (int k = 0; k < 3; ++k) outside += std::abs(both.Pixel(x, y)[k] - body.Pixel(x, y)[k]) > 1.5f / 255.0f;
                }
            CHECK(outside == 0);
            // Two points of the root's own colour, the pointer's and one 60 points from it.
            const auto lift = [&](const Image& image, double x, double y) {
                const int px = static_cast<int>(x * scale), py = static_cast<int>(y * scale);
                double sum = 0.0;
                for (int k = 0; k < 3; ++k) sum += std::abs(image.Pixel(px, py)[k] - body.Pixel(px, py)[k]);
                return sum;
            };
            CHECK(lift(little, 100.0, 58.0) > lift(little, 160.0, 58.0) + 2.0 / 255.0);
            CHECK(lift(both, 160.0, 58.0) > lift(little, 160.0, 58.0) + 2.0 / 255.0);
            CHECK(Platform::GetValidationCounts().errors == 0);
        }
}

TEST_CASE("component layers: the glow draws nothing at rest") {
    Rig rig;
    if (!rig.Open(1.0)) return;
    G::GlowTreeLayers glow;
    G::GlowValues values;
    values.radius = 66.0, values.scale = 4.0;
    glow.Update(values, false, {60, 38, 120, 44}, 22.0, 1.0);
    rig.root.AddSublayer(&glow.Root());
    rig.Draw();
    CHECK(Compare(rig.Read(), rig.Body(), rig.Body(), 1.0).over == 0);
}

TEST_CASE("component layers: a card's rounded clip cuts its content, and what is drawn after it draws its own vertices alone") {
    Rig rig;
    if (!rig.Open(1.0)) return;
    Render::Layer card, content, knob;
    card.SetMasksToBounds(true);
    C::SetLayerFrame(card, {40, 20, 120, 80});
    card.SetCornerRadius(16.0);
    C::SetLayerFrame(content, {-10, -10, 160, 120});
    C::SetLayerFill(content, {0.0f, 0.0f, 0.0f, 1.0f}, 1.0, 0.0);
    card.AddSublayer(&content);
    C::SetLayerFrame(knob, {180.0, 50.0, 6.0, 26.0});
    C::SetLayerFill(knob, {0.0f, 1.0f, 0.0f, 1.0f}, 0.4, 3.0);
    rig.root.AddSublayer(&card);
    rig.root.AddSublayer(&knob);
    rig.Draw();
    const Image got = rig.Read(), body = rig.Body();
    int stray = 0;
    for (int y = 0; y < got.height; ++y)
        for (int x = 0; x < got.width; ++x) {
            const bool inCard = x >= 40 && x < 160 && y >= 20 && y < 100, inKnob = x >= 180 && x < 186 && y >= 50 && y < 76;
            if (inCard || inKnob) continue;
            for (int k = 0; k < 3; ++k) stray += std::abs(got.Pixel(x, y)[k] - body.Pixel(x, y)[k]) > 1.5f / 255.0f;
        }
    CHECK(stray == 0);
    CHECK(std::abs(got.Pixel(41, 21)[1] - body.Pixel(41, 21)[1]) < 2.0f / 255.0f);   // outside the corner
    CHECK(got.Pixel(100, 60)[1] == 0.0f);
}

TEST_CASE("component layers: at scale 2 a partial frame draws the layers in the window's far half") {
    Rig rig;
    if (!rig.Open(2.0)) return;
    Render::Layer spot;
    C::SetLayerFrame(spot, {205, 95, 20, 20});
    C::SetLayerFill(spot, {1.0f, 0.0f, 0.0f, 1.0f}, 1.0, 0.0);
    rig.root.AddSublayer(&spot);
    rig.Draw();
    C::SetLayerFill(spot, {0.0f, 0.0f, 1.0f, 1.0f}, 1.0, 0.0);
    rig.Draw();
    const Image got = rig.Read();
    CHECK(got.Pixel(430, 210)[0] == 0.0f);
    CHECK(got.Pixel(430, 210)[2] == 1.0f);
}

TEST_CASE("component layers: a content blur of radius 0 makes no filter") {
    Render::Layer layer;
    C::SetContentEffect(layer, {1.0, 0.0, 1.0, 1.0});
    CHECK(layer.Fields().filters.empty());
    C::SetContentEffect(layer, {0.5, 4.0, 1.0, 1.0});
    CHECK(layer.Fields().filters.size() == 1);
    C::SetContentEffect(layer, {1.0, 0.0, 1.0, 1.0});
    CHECK(layer.Fields().filters.empty());
}

TEST_CASE("component layers: a content under a blur is the ideal Gaussian of it, past sigma 20 through the 8 by 8 box") {
    for (const double sigma : {8.0, 16.0, 24.0}) {
        Rig rig;
        if (!rig.Open(2.0)) return;
        Render::Layer spot;
        C::SetLayerFrame(spot, {100, 40, 40, 40});
        C::SetLayerFill(spot, {0.0f, 0.0f, 0.0f, 1.0f}, 1.0, 0.0);
        C::SetContentEffect(spot, {1.0, sigma / 2.0, 1.0, 1.0});
        for (Render::Layer& bar : rig.bars) bar.SetHidden(true);
        C::SetLayerFill(rig.root, {1.0f, 1.0f, 1.0f, 1.0f}, 1.0, 0.0);
        rig.root.AddSublayer(&spot);
        rig.Draw();
        const Image got = rig.Read();
        const auto edge = [&](double x, double from, double to) {
            return 0.5 * (std::erf((to - x) / (sigma * std::numbers::sqrt2)) - std::erf((from - x) / (sigma * std::numbers::sqrt2)));
        };
        double worst = 0.0;
        std::string at;
        for (int y = 2; y < 238; ++y)
            for (int x = 100; x < 380; ++x) {
                const double want = 1.0 - edge(x + 0.5, 200, 280) * edge(y + 0.5, 80, 160), d = (got.Pixel(x, y)[0] - want) * 255.0;
                if (std::abs(d) > worst) worst = std::abs(d), at = std::to_string(x) + ", " + std::to_string(y) + " by " + std::to_string(d);
            }
        std::string row;
        for (int x = 140; x < 340; x += 12) row += std::to_string(static_cast<int>(std::lround((got.Pixel(x, 120)[0] - 1.0 + edge(x + 0.5, 200, 280) * edge(120.5, 80, 160)) * 255.0))) + " ";
        MESSAGE("sigma " << sigma << ": worst " << worst << "/255 from the ideal Gaussian at " << at << "; row 120: " << row);
        CHECK(worst <= 5.0);
    }
}
