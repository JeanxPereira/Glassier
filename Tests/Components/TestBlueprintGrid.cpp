#include <doctest/doctest.h>

#include <Glassier/Components/BlueprintGrid.h>

using namespace Glassier;
using namespace Glassier::Components;

namespace {
float Red(const Image& image, int x, int y) { return image.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 4]; }
} // namespace

TEST_CASE("Blueprint: a line every spacing, the major one every majorEvery lines, paper between") {
    BlueprintStyle style;
    style.paper = {0.0f, 0.0f, 0.0f, 1.0f}, style.lines = {1.0f, 1.0f, 1.0f, 1.0f}, style.spacing = 10.0, style.majorEvery = 5;
    const Image image = BlueprintImage(style, {60.0, 60.0}, 2.0);
    REQUIRE(image.width == 120);
    CHECK(Red(image, 0, 7) == doctest::Approx(style.majorOpacity));
    CHECK(Red(image, 20, 7) == doctest::Approx(style.minorOpacity));
    CHECK(Red(image, 21, 7) == 0.0f);
    CHECK(Red(image, 7, 7) == 0.0f);
    CHECK(Red(image, 100, 7) == doctest::Approx(style.majorOpacity));
    CHECK(Red(image, 20, 100) == doctest::Approx(style.majorOpacity));
    CHECK(BlueprintTileSide(style) == 50.0);
}
