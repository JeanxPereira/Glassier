#include <Glassier/Window/Frame.h>

#include <Glassier/Material/WindowShadow.h>
#include <Glassier/Window/Metrics.h>

#include <algorithm>
#include <cmath>
#include <string>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Window;

namespace {

FrameLayers Paint(int w, int h, double scale, Appearance appearance, ActiveState state) {
    std::string error;
    FrameLayers layers;
    REQUIRE_MESSAGE(PaintFrameShadow({w, h, scale, appearance, state}, layers, &error), error);
    return layers;
}

} // namespace

TEST_CASE("The shadow is zero at the corners and beyond the profile's reach") {
    const FrameLayers layers = Paint(480, 300, 1.0, Appearance::Light, ActiveState::Active);
    const Image& s = layers.shadow;
    // The four corner pixels are 55.5 points from the rectangle on both axes, at the very end of
    // the Gaussian polynomial (tail of about 3e-4, SkyLightWindowShadowRendering.md): about 1e-4,
    // which stores as byte 0 (round(alpha x 255) == 0) but is not exactly 0.
    CHECK(s.Pixel(0, 0)[3] < 5e-4f);
    CHECK(s.Pixel(s.width - 1, 0)[3] < 5e-4f);
    CHECK(s.Pixel(0, s.height - 1)[3] < 5e-4f);
    CHECK(s.Pixel(s.width - 1, s.height - 1)[3] < 5e-4f);
    // The outermost pixel on every side, mid-edge, is 55.5 points from the profile's start or
    // beyond (2.8 x 20 = 56): at most the polynomial's tail, below 1e-3.
    CHECK(s.Pixel(0, 206)[3] < 1e-3f);
    CHECK(s.Pixel(s.width - 1, 206)[3] < 1e-3f);
    CHECK(s.Pixel(296, 0)[3] < 1e-3f);
    CHECK(s.Pixel(296, s.height - 1)[3] < 1e-3f);
}

TEST_CASE("Dark active: the rim is painted on the shadow, one pixel outside the top edge") {
    const FrameLayers layers = Paint(480, 300, 1.0, Appearance::Dark, ActiveState::Active);
    CHECK(layers.shadow.Pixel(56 + 240, 38 - 1)[3] >= 0.95f);
    CHECK(layers.shadow.Pixel(56 + 240, 38 - 2)[3] < 0.95f);
}

TEST_CASE("Body below the minimum sets NOT VERIFIED and returns empty layers") {
    std::string error;
    FrameLayers layers;
    CHECK_FALSE(PaintFrameShadow({160, 160, 1.0, Appearance::Light, ActiveState::Active}, layers, &error));
    CHECK(error.rfind("NOT VERIFIED:", 0) == 0);
    CHECK(layers.shadow.width == 0);
    CHECK(layers.shadow.rgba.empty());
}

TEST_CASE("Body at the minimum paints") {
    const FrameLayers layers = Paint(161, 161, 1.0, Appearance::Light, ActiveState::Active);
    CHECK(layers.shadow.width == 161 + 112);
    CHECK(layers.shadow.height == 161 + 112);
}

TEST_CASE("Shadow and rim are symmetric about the body's own axis") {
    const FrameLayers layers = Paint(480, 300, 1.0, Appearance::Light, ActiveState::Active);
    // Body spans x = 56 .. 536: pixel x mirrors to 591 - x.
    for (int y = 0; y < layers.shadow.height; ++y) {
        for (int x = 0; x < layers.shadow.width; ++x) {
            CHECK(layers.shadow.Pixel(x, y)[3] == layers.shadow.Pixel(591 - x, y)[3]);
        }
    }
}
