#include <doctest/doctest.h>

#include <Glassier/Components/ColorSlider.h>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("ColorSlider: the knob travels A / 2 to W - A / 2") {
    CHECK(ColorSliderKnobCentre(0.0, 236.0) == doctest::Approx(10.5));
    CHECK(ColorSliderKnobCentre(1.0, 236.0) == doctest::Approx(225.5));
    CHECK(ColorSliderKnobCentre(0.5, 236.0) == doctest::Approx(118.0));
}

TEST_CASE("ColorSlider: the black ring follows the knob colour's luma") {
    CHECK(ColorSliderRingOpacity({0.0f, 0.0f, 0.0f, 1.0f}) == doctest::Approx(0.1));
    CHECK(ColorSliderRingOpacity({1.0f, 1.0f, 1.0f, 1.0f}) == doctest::Approx(0.4));
}

TEST_CASE("ColorSlider: a gradient's colour between and past its stops") {
    const std::vector<ColorStop> stops{{{1.0f, 0.0f, 0.0f, 1.0f}, 0.0}, {{0.0f, 0.0f, 1.0f, 0.0f}, 1.0}};
    const Color mid = ColorSliderGradientAt(stops, 0.25);
    CHECK(mid.r == doctest::Approx(0.75));
    CHECK(mid.b == doctest::Approx(0.25));
    CHECK(mid.a == doctest::Approx(0.75));
    CHECK(ColorSliderGradientAt(stops, -1.0).r == 1.0f);
    CHECK(ColorSliderGradientAt(stops, 2.0).b == 1.0f);
}
