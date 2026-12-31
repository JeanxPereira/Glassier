#include <doctest/doctest.h>

#include <Glassier/Components/ColorPanel.h>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("ColorPanel: the opacity row's field, slider and the grown picker") {
    const ColorPanelLayout layout = ColorPanelLayoutOf({266.0, 603.0});
    CHECK(layout.picker.height == doctest::Approx(332.0));
    CHECK(layout.opacityField.x == doctest::Approx(196.0));
    CHECK(layout.opacitySlider.width == doctest::Approx(168.0));
    CHECK(layout.opacitySlider.y + layout.opacitySlider.height * 0.5 == doctest::Approx(layout.opacityField.y + 13.0));
}

TEST_CASE("ColorPanel: swatch cells fill whole 19 point columns, two rows") {
    const std::vector<Rect> cells = ColorPanelSwatchCells({57.0, 423.0, 189.0, 60.0});
    REQUIRE(cells.size() == 20);
    CHECK(cells[9].x == doctest::Approx(57.0 + 9 * 19.0));
    CHECK(cells[10].y == doctest::Approx(442.0));
}

#include <Glassier/Components/ColorValueField.h>

TEST_CASE("ColorValueField: values through the panel's formatters") {
    CHECK(ColorValueText(0.5, ColorValueFormat::Percent) == "50%");
    CHECK(ColorValueText(0.125, ColorValueFormat::Percent) == "12%");
    CHECK(ColorValueText(1.0 / 3.0, ColorValueFormat::Degrees) == "120\xC2\xB0");
    CHECK(ColorValueText(0.5, ColorValueFormat::Byte) == "128");
    CHECK(ColorValueText(0.25, ColorValueFormat::Float) == "0.250");
    CHECK(*ColorValueOfText("128", ColorValueFormat::Byte) == doctest::Approx(128.0 / 255.0));
    CHECK(*ColorValueOfText("40%", ColorValueFormat::Percent) == doctest::Approx(0.4));
    CHECK(*ColorValueOfText("400", ColorValueFormat::Degrees) == doctest::Approx(1.0));
    CHECK_FALSE(ColorValueOfText("abc", ColorValueFormat::Byte).has_value());
    CHECK(ColorValueStep(0.0, 10.0, ColorValueFormat::Byte) == doctest::Approx(10.0 / 255.0));
    CHECK(ColorValueStep(0.99, 10.0, ColorValueFormat::Percent) == doctest::Approx(1.0));
}

TEST_CASE("ColorValueField: the hex text rounds a half down") {
    CHECK(ColorHexText({1.0f, 0.5f, 0.0f, 1.0f}) == "FF7F00");
    const std::optional<Color> c = ColorOfHexText("#80ff00");
    REQUIRE(c.has_value());
    CHECK(c->r == doctest::Approx(128.0 / 255.0));
    CHECK(c->g == doctest::Approx(1.0));
    CHECK_FALSE(ColorOfHexText("12345").has_value());
}

TEST_CASE("ColorPanel: the hue track's 37 stops and the switch's height change") {
    ColorPanelValue value;
    value.hsb = {0.5, 0.0, 0.0};
    const std::vector<ColorStop> hue = ColorChannelGradient(ColorChannel::Hue, value);
    REQUIRE(hue.size() == 37);
    CHECK(hue[18].location == doctest::Approx(0.5));
    CHECK(hue[0].color.r == doctest::Approx(0.01f));
    CHECK(ColorPanelBody(ColorPanelPicker::Sliders).height == doctest::Approx(479.0));
}

#include <Glassier/Components/ColorPencils.h>

TEST_CASE("ColorPencils: the frames of _calculateFrameForPencil:atRow:column: at the nib's 184 x 500") {
    const Size grid{184.0, 500.0};
    const Rect first = ColorPencilFrame(grid, 0, 0, 0.0);
    CHECK(first.width == doctest::Approx(184.0 / 12.0 + 0.7));
    CHECK(first.height == doctest::Approx(first.width * 7.2));
    CHECK(first.y == doctest::Approx(0.0));
    const Rect lower = ColorPencilFrame(grid, 3, 11, 0.0);
    CHECK(lower.x == doctest::Approx(11.0 * 184.0 / 12.0));
    CHECK(lower.y == doctest::Approx(3.0 * 500.0 / 4.553191489361702));
    const double unit = first.width * 15.0 / 19.0;
    CHECK(ColorPencilFrame(grid, 1, 0, ColorPencilRise(false, true)).y == doctest::Approx(500.0 / 4.553191489361702 - unit));
    CHECK(ColorPencilRise(true, false) == doctest::Approx(0.4));
    CHECK(ColorPencilRise(true, true) == doctest::Approx(1.0));
}

TEST_CASE("ColorPencils: the topmost opaque pencil takes the point") {
    auto opaque = std::make_shared<Image>(Image::Make(2, 2));
    for (std::size_t i = 3; i < opaque->rgba.size(); i += 4) opaque->rgba[i] = 1.0f;
    std::vector<ColorPencil> pencils(24, ColorPencil{"", {}, opaque});
    const Size grid{184.0, 500.0};
    const std::vector<double> rises(24, 0.0);
    const Rect visible{0.0, -44.0, 184.0, 544.0};
    // Row 1 lies over row 0 where they cross.
    const Rect second = ColorPencilFrame(grid, 1, 0, 0.0);
    CHECK(ColorPencilAt({second.x + 2.0, second.y + 2.0}, grid, visible, pencils, rises) == 12);
    CHECK(ColorPencilAt({2.0, 2.0}, grid, visible, pencils, rises) == 0);
    CHECK_FALSE(ColorPencilAt({-1.0, 2.0}, grid, visible, pencils, rises).has_value());
}

TEST_CASE("ColorValueField: a floating point field steps a hundredth") {
    CHECK(ColorValueStep(0.5, 1.0, ColorValueFormat::Float) == doctest::Approx(0.51));
    CHECK(ColorValueStep(0.5, -10.0, ColorValueFormat::Degrees) == doctest::Approx(0.5 - 10.0 / 360.0));
}

#include "Components/ColorPanel/ColorImagePicker.h"

TEST_CASE("ColorImagePicker: _adjustPointToBounds: rounds the corners 6 and keeps a pixel inside") {
    const Size bounds{226.0, 150.0};
    const Point corner = ColorImageClamp({0.0, 0.0}, bounds);
    CHECK(std::hypot(corner.x - 6.0, corner.y - 6.0) == doctest::Approx(6.0));
    const Point edge = ColorImageClamp({300.0, 70.0}, bounds);
    CHECK(edge.x == doctest::Approx(225.0));
    CHECK(edge.y == doctest::Approx(70.0));
    const Point inside = ColorImageClamp({100.0, 40.0}, bounds);
    CHECK(inside.x == doctest::Approx(100.0));
}

TEST_CASE("ColorImagePicker: the picture's pixel under a point, y up, white without a picture") {
    Image picture = Image::Make(2, 2);
    // Top row red, bottom row blue, opaque.
    const float rows[2][4] = {{1.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 1.0f, 1.0f}};
    for (int y = 0; y < 2; ++y)
        for (int x = 0; x < 2; ++x)
            for (int c = 0; c < 4; ++c) picture.rgba[(y * 2 + x) * 4 + c] = rows[y][c];
    CHECK(ColorImageAt(&picture, {10.0, 90.0}, {100.0, 100.0}).r == doctest::Approx(1.0f));
    CHECK(ColorImageAt(&picture, {10.0, 10.0}, {100.0, 100.0}).b == doctest::Approx(1.0f));
    CHECK(ColorImageAt(nullptr, {10.0, 10.0}, {100.0, 100.0}).g == doctest::Approx(1.0f));
}
