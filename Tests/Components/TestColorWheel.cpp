#include <doctest/doctest.h>

#include <Glassier/Components/ColorWheel.h>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("ColorWheel: a point and its hue and saturation agree, the rim holds a point outside") {
    const double side = 182.0;
    const Point at = ColorWheelPoint(side, 0.25, 1.0);   // straight up: hue 0.25 is 90 degrees, y up
    CHECK(at.x == doctest::Approx(91.0));
    CHECK(at.y == doctest::Approx(180.0));
    const ColorHSB back = ColorWheelHSB({91.0, 180.0}, side, 0.5);
    CHECK(back.hue == doctest::Approx(0.25));
    CHECK(back.brightness == 0.5);
    Point outside{400.0, 90.0};
    CHECK_FALSE(ColorWheelInside(outside, side));
    CHECK(outside.x == doctest::Approx(181.0));   // r = 90: the rim at r + 1 + r
    Point centre{91.0, 91.0};
    CHECK(ColorWheelInside(centre, side));
}

TEST_CASE("ColorWheel: HSB and RGB turn into each other") {
    const Color red = ColorFromHSB({0.0, 1.0, 1.0}, 1.0f);
    CHECK(red.r == 1.0f);
    CHECK(red.g == 0.0f);
    const ColorHSB hsb = HSBOfColor({0.2f, 0.4f, 0.8f, 1.0f});
    const Color back = ColorFromHSB(hsb, 1.0f);
    CHECK(back.r == doctest::Approx(0.2));
    CHECK(back.g == doctest::Approx(0.4));
    CHECK(back.b == doctest::Approx(0.8));
}

TEST_CASE("ColorWheelImage: white in the middle, red at +x, clear past the radius") {
    const Image image = ColorWheelImage(50.0);
    REQUIRE(image.width == 100);
    const auto pixel = [&](int x, int y) { return &image.rgba[(static_cast<std::size_t>(y) * 100 + static_cast<std::size_t>(x)) * 4]; };
    CHECK(pixel(50, 49)[0] == doctest::Approx(1.0).epsilon(0.01));
    CHECK(pixel(50, 49)[2] == doctest::Approx(1.0).epsilon(0.01));
    CHECK(pixel(97, 49)[0] == doctest::Approx(1.0).epsilon(0.01));
    CHECK(pixel(97, 49)[2] < 0.1f);
    CHECK(pixel(0, 0)[3] == 0.0f);
}
