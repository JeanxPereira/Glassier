#include <Glassier/Material/WindowShadow.h>
#include <Glassier/Window/Metrics.h>

#include <cmath>
#include <cstdint>
#include <numbers>
#include <stdexcept>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Material;

namespace {

struct SentCase {
    Appearance appearance;
    ActiveState state;
    double rimAt1, rimAt2, innerAt1, innerAt2;
};

struct LayerCase {
    Appearance appearance;
    ActiveState state;
    double radius, opacity, offset, rimOpacity;
    bool soft;
    double rimWidth1, rimWidth2, borderAlpha, borderWidth1, borderWidth2;
};

} // namespace

namespace {

ShadowLayerProperties LightActive() {
    return ShadowProperties(ShadowRecordFor(Appearance::Light, ActiveState::Active, 1.0), 1.0);
}

} // namespace

TEST_CASE("PaintShadow along the left edge, above the top edge, and symmetry") {
    // Target 600 x 420, body (56, 38, 480, 300), light active. Sample centres are at i + 0.5,
    // so "10 points left" is pixel 45 (centre 45.5, 10.5 points from the edge); the offset
    // rectangle starts at y = 38 + 18 = 56 and its vertical middle is 56 + 150 = 206.
    const ShadowLayerProperties properties = LightActive();
    Image image = Image::Make(600, 420);
    PaintShadow(image, {56, 38, 480, 300}, properties, 1.0, true);
    const double opacity = properties.shadowOpacityByte / 255.0;

    const float* left = image.Pixel(45, 206);
    // A Gaussian of sigma 20 across a straight edge; the shader's polynomial is within 0.003 of it.
    const double coverage = 0.5 * std::erfc(10.5 / (20.0 * std::numbers::sqrt2));
    CHECK(std::abs(left[3] - opacity * coverage) < 0.003);
    CHECK(left[0] == 0.0f);
    CHECK(left[1] == 0.0f);
    CHECK(left[2] == 0.0f);

    // 10.5 points above the offset rectangle's top edge (y = 56), pixel row 45, middle column.
    const float* top = image.Pixel(296, 45);
    CHECK(std::abs(top[3] - opacity * coverage) < 0.003);

    // Inside the offset rectangle's middle the coverage is 1: opacity.
    CHECK(std::abs(image.Pixel(296, 206)[3] - opacity) < 0.001);

    // Mirror about the body's vertical axis x = 296: pixel x maps to 591 - x.
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < 592; ++x) {
            CHECK(image.Pixel(x, y)[3] == image.Pixel(591 - x, y)[3]);
        }
    }
}

TEST_CASE("PaintShadow is zero beyond 2.8 sigma") {
    // The plan's "57 points left of the body" lies outside a 600-pixel target for a body at
    // x = 56, so the body is placed at x = 57: pixel 0 has its centre 56.5 points from the edge.
    Image image = Image::Make(600, 420);
    PaintShadow(image, {57, 38, 480, 300}, LightActive(), 1.0, true);
    CHECK(image.Pixel(0, 206)[3] == 0.0f);
    CHECK(image.Pixel(20, 206)[3] > 0.0f);
}

TEST_CASE("PaintShadow falls off monotonically toward the corner") {
    Image image = Image::Make(600, 420);
    PaintShadow(image, {56, 38, 480, 300}, LightActive(), 1.0, true);
    float previous = 2.0f;
    for (int i = 0; i < 40; ++i) {
        const float alpha = image.Pixel(56 - i, 56 - i)[3];
        CHECK(alpha <= previous + 5e-4f); // the polynomial wiggles by under 3e-4 in the tail
        previous = alpha;
    }
}

TEST_CASE("PaintShadow outside the built paths reports NOT VERIFIED") {
    Image small = Image::Make(300, 300);
    // 2 E = 160.9 is not below a 150 point side: ShadowCache, unread.
    CHECK_THROWS_AS(PaintShadow(small, {56, 56, 150, 150}, LightActive(), 1.0, true), std::runtime_error);
    CHECK_THROWS_AS(PaintShadow(small, {56, 56, 150, 150}, LightActive(), 1.0, false), std::runtime_error);
}
