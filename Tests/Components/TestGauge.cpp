#include <Glassier/Components/Gauge.h>

#include <doctest/doctest.h>

#include <cmath>
#include <numbers>

using namespace Glassier;
using namespace Glassier::Components;

namespace {

// The picture's alpha at a point from its middle.
float AlphaAt(const Image& image, double scale, double x, double y) {
    const int px = static_cast<int>(image.width * 0.5 + x * scale), py = static_cast<int>(image.height * 0.5 + y * scale);
    return image.rgba[static_cast<std::size_t>(py * image.width + px) * 4 + 3];
}

// A point of a ring's middle line, by its angle in turns clockwise from the top.
Point On(double turns) {
    const double radius = (58.0 - 58.0 / 10.5) * 0.5, angle = (turns - 0.25) * 2.0 * std::numbers::pi;
    return {radius * std::cos(angle), radius * std::sin(angle)};
}

} // namespace

TEST_CASE("Gauge: a closed ring is full clockwise from the top up to its value, over a fainter whole one") {
    const Image image = DrawGaugeInk({.width = 58, .height = 58, .ring = true, .value = 0.25}, 4.0);
    const auto at = [&](double turns) { return AlphaAt(image, 4.0, On(turns).x, On(turns).y); };
    CHECK(at(0.1) == 1.0f);
    CHECK(at(0.2) == 1.0f);
    CHECK(at(0.5) == doctest::Approx(0.35f));
    CHECK(at(0.85) == doctest::Approx(0.35f));
    CHECK(AlphaAt(image, 4.0, 0.0, 0.0) == 0.0f);
}

TEST_CASE("Gauge: a closed ring ends in its first colour where it is full, and begins in the last") {
    const Image image = DrawGaugeInk({.width = 58, .height = 58, .ring = true, .value = 1.0, .colors = {{1, 0, 0, 1}, {0, 0, 1, 1}}}, 4.0);
    const auto pixel = [&](double turns) {
        const Point p = On(turns);
        return &image.rgba[static_cast<std::size_t>(static_cast<int>(image.height * 0.5 + p.y * 4.0) * image.width + static_cast<int>(image.width * 0.5 + p.x * 4.0)) * 4];
    };
    CHECK(pixel(0.05)[2] > 0.9f);
    CHECK(pixel(0.95)[0] > 0.9f);
}

TEST_CASE("Gauge: an open ring leaves its gap at the bottom, and clears a little around its dot") {
    const Image image = DrawGaugeInk({.width = 58, .height = 58, .ring = true, .value = 0.5, .gap = std::numbers::pi * 0.5, .marker = true}, 4.0);
    const auto at = [&](double turns) { return AlphaAt(image, 4.0, On(turns).x, On(turns).y); };
    CHECK(at(0.5) == 0.0f);
    CHECK(at(0.25) == 1.0f);
    CHECK(at(0.0) == 1.0f);   // the dot, at the top
    const double beside = (58.0 / 10.5 * 0.5 + 58.0 / 50.0) / ((58.0 - 58.0 / 10.5) * 0.5) / (2.0 * std::numbers::pi);
    CHECK(at(beside) == 0.0f);
    CHECK(at(-beside) == 0.0f);
}

TEST_CASE("Gauge: from right to left a line's dot is at the other end") {
    const Image image = DrawGaugeInk({.width = 100, .height = 16, .value = 0.0, .marker = true, .mirrored = true}, 2.0);
    CHECK(AlphaAt(image, 2.0, 46.0, 0.0) == 1.0f);
    CHECK(AlphaAt(image, 2.0, 40.0, 0.0) == 0.0f);
    CHECK(AlphaAt(image, 2.0, -46.0, 0.0) == 1.0f);
    CHECK(AlphaAt(image, 2.0, -40.0, 0.0) == 1.0f);
}
