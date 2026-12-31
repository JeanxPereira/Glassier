// IconRendering's rules: the automatic gradient of a one-colour enclosure (Apple's stops for Black and Cyan) and the chiclet's
// place in an icon.
#include <Glassier/Icon/IconRendering.h>

#include <doctest/doctest.h>

#include <cmath>

using namespace Glassier;

namespace {

int Byte(float v) { return static_cast<int>(std::lround(v * 255.0f)); }

} // namespace

TEST_CASE("IconRendering: the automatic gradient lifts the top stop by the colour's luma band") {
    const auto black = Icon::AutomaticGradient({0, 0, 0, 1});
    REQUIRE(black);
    CHECK(Byte(black->top.r) == 0x0A);
    CHECK(Byte(black->bottom.r) == 0x00);
    const auto cyan = Icon::AutomaticGradient({0.0f, 192 / 255.0f, 232 / 255.0f, 1});
    REQUIRE(cyan);
    CHECK(Byte(cyan->top.r) == 0x0C);
    CHECK(Byte(cyan->top.g) == 0xD0);
    CHECK(Byte(cyan->top.b) == 0xF9);
    CHECK_FALSE(Icon::AutomaticGradient({1, 1, 1, 1}));
}

TEST_CASE("IconRendering: the chiclet sits in whole points inside the icon") {
    const Icon::IconGeometry g = Icon::IconGeometryFor(24);
    CHECK(g.chiclet.x == 2.0);
    CHECK(g.chiclet.width == 20.0);
    CHECK(g.sizeClass == 0);
    CHECK(Icon::IconGeometryFor(128).sizeClass == 2);
}
