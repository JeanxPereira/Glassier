#include "Material/WindowRim.h"
#include <Glassier/Window/Metrics.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Material;

namespace {

ShadowLayerProperties LightActive() {
    // SkyLight\WindowShadowRendering.md result table: rimOpacity 0.3 soft, rimWidth 1.0 at 1x.
    ShadowLayerProperties p{};
    p.rimOpacity = 0.3;
    p.rimWidth = 1.0;
    p.softRim = true;
    p.rimWhite = false;
    p.cornerRadius = Glassier::Window::CornerRadius;
    return p;
}

ShadowLayerProperties DarkActive() {
    // Same table: rimOpacity 0.95 hard, rimWidth 1.0 at 1x.
    ShadowLayerProperties p{};
    p.rimOpacity = 0.95;
    p.rimWidth = 1.0;
    p.softRim = false;
    p.rimWhite = false;
    p.cornerRadius = Glassier::Window::CornerRadius;
    return p;
}

// Body at integer pixels; 60 + 480 + 60 = 600 so the target is symmetric about its vertical axis.
const Rect Body{60, 38, 480, 300};

} // namespace

TEST_CASE("PaintRim: light active, 1x") {
    Image image = Image::Make(600, 420);
    PaintRim(image, Body, LightActive(), 1.0);
    const int cx = 300;
    // Row centred 0.5 pt above the top edge.
    const float* top = image.Pixel(cx, 37);
    // A soft rim falls off across its width: less than its opacity half a point out.
    CHECK(top[3] > 0.1f);
    CHECK(top[3] < 0.2f);
    CHECK(top[0] == 0.0f);
    CHECK(top[1] == 0.0f);
    CHECK(top[2] == 0.0f);
    // Row centred 1.5 pt above.
    CHECK(image.Pixel(cx, 36)[3] == 0.0f);
    // Row inside the body is untouched.
    CHECK(image.Pixel(cx, 40)[3] == 0.0f);
    // The other three sides use the same band.
    CHECK(image.Pixel(cx, 338)[3] == doctest::Approx(top[3]));
    CHECK(image.Pixel(59, 200)[3] == doctest::Approx(top[3]));
    CHECK(image.Pixel(540, 200)[3] == doctest::Approx(top[3]));
}

TEST_CASE("PaintRim: dark active, 1x") {
    Image image = Image::Make(600, 420);
    PaintRim(image, Body, DarkActive(), 1.0);
    const float* top = image.Pixel(300, 37);
    CHECK(top[3] == doctest::Approx(0.95).epsilon(1e-6));
    CHECK(top[0] == 0.0f);
    CHECK(image.Pixel(300, 36)[3] == 0.0f);
}

TEST_CASE("PaintRim: a white rim has every component scaled by rimOpacity") {
    Image image = Image::Make(600, 420);
    ShadowLayerProperties p = DarkActive();
    p.rimWhite = true;
    PaintRim(image, Body, p, 1.0);
    const float* top = image.Pixel(300, 37);
    CHECK(top[0] == doctest::Approx(0.95));
    CHECK(top[1] == doctest::Approx(0.95));
    CHECK(top[2] == doctest::Approx(0.95));
    CHECK(top[3] == doctest::Approx(0.95));
}

TEST_CASE("PaintRim: premultiplied source-over onto the destination") {
    Image image = Image::Make(600, 420);
    float* d = image.Pixel(300, 37);
    d[0] = 0.5f;
    d[1] = 0.5f;
    d[2] = 0.5f;
    d[3] = 1.0f;
    PaintRim(image, Body, DarkActive(), 1.0);
    // out = S + (1 - S.a) x D, S = (0, 0, 0, 0.95)
    CHECK(d[0] == doctest::Approx(0.05f * 0.5f));
    CHECK(d[3] == doctest::Approx(0.95f + 0.05f));
}

TEST_CASE("PaintRim: symmetric about the vertical axis, corners included") {
    Image image = Image::Make(600, 420);
    PaintRim(image, Body, LightActive(), 1.0);
    bool anyCorner = false;
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            const float* a = image.Pixel(x, y);
            const float* b = image.Pixel(image.width - 1 - x, y);
            for (int c = 0; c < 4; ++c) {
                CHECK(a[c] == doctest::Approx(b[c]).epsilon(1e-5).scale(1.0));
            }
            if (y < 50 && x < 80 && a[3] > 0.0f) {
                anyCorner = true;
            }
        }
    }
    CHECK(anyCorner);
}

TEST_CASE("PaintRim: the corner patch rim stays inside the grid and is monotone away from the edge") {
    Image image = Image::Make(600, 420);
    PaintRim(image, Body, DarkActive(), 1.0);
    // Nothing outside the rectangle grown by w, nothing farther than w out of the top-left corner
    // along the diagonal.
    CHECK(image.Pixel(58, 36)[3] == 0.0f);
    CHECK(image.Pixel(10, 10)[3] == 0.0f);
    // On the left edge's row at mid height the band is full.
    CHECK(image.Pixel(59, 200)[3] == doctest::Approx(0.95));
}

TEST_CASE("PaintRim: 2x with a 0.5 pt dark rim covers the pixel at 0.25 pt") {
    Image image = Image::Make(1200, 840);
    ShadowLayerProperties p = DarkActive();
    p.rimWidth = 0.5;
    PaintRim(image, Rect{120, 76, 960, 600}, p, 2.0);
    CHECK(image.Pixel(600, 75)[3] == doctest::Approx(0.95).epsilon(1e-6));
    CHECK(image.Pixel(600, 74)[3] == 0.0f);
}

TEST_CASE("PaintRim: a body with min(W, H) / R below 2 is NOT VERIFIED") {
    Image image = Image::Make(200, 200);
    // R = 16 x 1.528665 = 24.45864; 48 / R is 1.96.
    try {
        PaintRim(image, Rect{50, 50, 48, 100}, LightActive(), 1.0);
        FAIL("expected a throw");
    } catch (const std::runtime_error& e) {
        CHECK(std::string(e.what()).rfind("NOT VERIFIED:", 0) == 0);
    }
}
