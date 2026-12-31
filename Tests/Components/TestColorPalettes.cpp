#include <doctest/doctest.h>

#include <Glassier/Components/ColorPalettes.h>

using namespace Glassier;
using namespace Glassier::Components;

namespace {

ColorPalette Palette() {
    ColorPalette p;
    p.name = "Apple", p.title = "Apple";
    const auto add = [&](const char* title, Color c) { p.colors.push_back({title, title, c, c}); };
    add("Black", {0.0f, 0.0f, 0.0f, 1.0f});
    add("Blue", {0.0f, 0.2f, 1.0f, 1.0f});
    add("Light Blue", {0.4f, 0.6f, 1.0f, 1.0f});
    add("Red", {1.0f, 0.1f, 0.0f, 1.0f});
    return p;
}

} // namespace

TEST_CASE("ColorPalettes: the search keeps the list's order and ignores case") {
    const ColorPalette p = Palette();
    CHECK(ColorPaletteRows(p, "").size() == 4);
    CHECK(ColorPaletteRows(p, "BLUE") == std::vector<int>{1, 2});
    CHECK(ColorPaletteRows(p, "ue") == std::vector<int>{1, 2});
    CHECK(ColorPaletteRows(p, "green").empty());
}

TEST_CASE("ColorPalettes: rows start below the inset and nothing is hit between or past them") {
    CHECK_FALSE(ColorPaletteRowAt(5.0, 4).has_value());
    CHECK(ColorPaletteRowAt(10.0, 4) == 0);
    CHECK(ColorPaletteRowAt(29.9, 4) == 0);
    CHECK(ColorPaletteRowAt(30.0, 4) == 1);
    CHECK(ColorPaletteRowAt(50.0, 4) == 2);
    CHECK_FALSE(ColorPaletteRowAt(90.0, 4).has_value());
    CHECK(ColorPaletteContentHeight(4) == doctest::Approx(100.0));
}

TEST_CASE("ColorPalettes: the panel's colour selects its row, the current one first") {
    ColorPalette p = Palette();
    const std::vector<int> all = ColorPaletteRows(p, "");
    CHECK(ColorPaletteMatch(p, all, std::nullopt, {1.0f, 0.1f, 0.0f, 1.0f}, Appearance::Light) == 3);
    CHECK_FALSE(ColorPaletteMatch(p, all, std::nullopt, {0.5f, 0.5f, 0.5f, 1.0f}, Appearance::Light).has_value());
    p.colors.push_back({"Red 2", "Red 2", Color{1.0f, 0.1f, 0.0f, 1.0f}, Color{1.0f, 0.1f, 0.0f, 1.0f}});
    CHECK(ColorPaletteMatch(p, ColorPaletteRows(p, ""), 4, {1.0f, 0.1f, 0.0f, 1.0f}, Appearance::Light) == 4);
    CHECK_FALSE(ColorPaletteMatch(p, ColorPaletteRows(p, "blue"), std::nullopt, {1.0f, 0.1f, 0.0f, 1.0f}, Appearance::Light).has_value());
}
