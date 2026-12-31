#define DOCTEST_CONFIG_IMPLEMENT
#include <Glassier/Window/Metrics.h>
#include <Glassier/Window/TrafficLights.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include "../AppleResources.h"

using namespace Glassier;
using namespace Glassier::Window;

namespace {

std::filesystem::path AppleDir() { return AssetRoot(); }

bool CatalogPresent(const std::filesystem::path& apple) {
    return !apple.empty() && std::filesystem::exists(Glassier::Asset::PrivateFrameworkResources(apple, "DesignLibrary") / "Assets.car");
}

} // namespace

TEST_CASE("all sixteen bodies load from the catalog with their sizes") {
    const std::filesystem::path apple = AppleDir();
    for (int appearance = 0; appearance < 2; ++appearance) {
        for (double scale : {1.0, 2.0}) {
            TrafficLightAssets assets;
            std::string error;
            REQUIRE_MESSAGE(LoadTrafficLightAssets(apple.wstring(),
                                                   appearance == 0 ? Appearance::Light
                                                                   : Appearance::Dark,
                                                   scale, &assets, &error),
                            error);
            const int size = scale == 1.0 ? 22 : 44;
            for (const Image& image : {assets.active[0], assets.active[1], assets.active[2],
                                       assets.inactive}) {
                CHECK(image.width == size);
                CHECK(image.height == size);
            }
        }
    }
}

TEST_CASE("the six glyphs load at 14 x 14 points and draw only inside the button frame") {
    const std::filesystem::path apple = AppleDir();
    for (int appearance = 0; appearance < 2; ++appearance) {
        const Appearance look = appearance == 0 ? Appearance::Light : Appearance::Dark;
        for (double scale : {1.0, 2.0}) {
            TrafficLightAssets assets;
            std::string error;
            REQUIRE_MESSAGE(LoadTrafficLightAssets(apple.wstring(), look, scale, &assets, &error), error);
            const int side = static_cast<int>(14 * scale);
            for (const Image& glyph : assets.glyphs) {
                CHECK(glyph.width == side);
                CHECK(glyph.height == side);
            }
            // Pressed, a button changes only inside its frame, 4 points in from the bitmap's edge.
            TrafficLightWindowState window;
            window.appearance = look;
            window.edited = true;
            TrafficLightVisual idle, pressed;
            idle.interactionState = pressed.interactionState = 3;
            idle.glyphOpacity = 0.0;
            pressed.pressOpacity = 1.0;
            const int first = static_cast<int>(4 * scale);
            for (int i = 0; i < 3; ++i) {
                const Image before = PaintTrafficLightButton(assets, window, idle, i, scale);
                const Image after = PaintTrafficLightButton(assets, window, pressed, i, scale);
                int inside = 0, outside = 0;
                for (int y = 0; y < after.height; ++y)
                    for (int x = 0; x < after.width; ++x) {
                        const float *a = before.Pixel(x, y), *b = after.Pixel(x, y);
                        if (a[0] == b[0] && a[1] == b[1] && a[2] == b[2]) continue;
                        ++(x >= first && x < first + side && y >= first && y < first + side ? inside : outside);
                    }
                CHECK(inside > 0);
                CHECK(outside == 0);
            }
        }
    }
}

int main(int argc, char** argv) {
    const std::filesystem::path apple = AppleDir();
    if (!CatalogPresent(apple) || !std::filesystem::exists(Glassier::Asset::SystemFont(apple))) {
        std::cout << "NOT VERIFIED: Assets lacks DesignLibrary's Assets.car or Fonts/SFNS.ttf; run ExtractApple from the repository root\n";
        return 2;
    }
    doctest::Context context(argc, argv);
    return context.run();
}
