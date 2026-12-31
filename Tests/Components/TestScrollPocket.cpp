#include <Glassier/Components/ScrollPocket.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("ScrollPocket: the recipe follows from the style, what lies over it and the background") {
    using enum ScrollPocketRecipe;
    const ScrollPocketElements toolbar{.controls = true, .title = true, .sticky = true}, buttons{.widgets = true}, bar{.widgets = false, .sticky = true};
    const auto automatic = ScrollPocketStyle::Automatic;
    CHECK(ScrollPocketRecipeOf(automatic, toolbar, true, false) == ThinFilm);
    CHECK(ScrollPocketRecipeOf(automatic, buttons, false, false) == Soft);
    CHECK(ScrollPocketRecipeOf(automatic, buttons, true, false) == ThinFilm);
    CHECK(ScrollPocketRecipeOf(automatic, bar, true, false) == Glass);
    CHECK(ScrollPocketRecipeOf(automatic, {}, true, false, false) == None);
    // Reduced transparency comes before hard, the opaque style before both.
    CHECK(ScrollPocketRecipeOf(ScrollPocketStyle::Hard, toolbar, true, false) == Hard);
    CHECK(ScrollPocketRecipeOf(ScrollPocketStyle::Hard, toolbar, true, true) == ReducedTransparency);
    CHECK(ScrollPocketRecipeOf(ScrollPocketStyle::Opaque, toolbar, true, true) == Opaque);
    // A band of glass comes after hard and before the rest.
    CHECK(ScrollPocketRecipeOf(automatic, toolbar, true, false, true, true) == Palette);
    CHECK(ScrollPocketRecipeOf(ScrollPocketStyle::Hard, toolbar, true, false, true, true) == Hard);
}

TEST_CASE("ScrollPocket: glass makes a palette when it covers the pocket's width as one") {
    const Size pocket{400.0, 60.0};
    const Rect whole[] = {{12.0, 8.0, 376.0, 36.0}};
    CHECK(ScrollPocketPaletteOf(whole, std::nullopt, pocket) == ScrollPocketPalette{8.0, 44.0});
    const Rect close[] = {{12.0, 8.0, 180.0, 36.0}, {208.0, 10.0, 180.0, 36.0}}, apart[] = {{12.0, 8.0, 180.0, 36.0}, {209.0, 8.0, 179.0, 36.0}};
    CHECK(ScrollPocketPaletteOf(close, std::nullopt, pocket) == ScrollPocketPalette{8.0, 46.0});
    CHECK_FALSE(ScrollPocketPaletteOf(apart, std::nullopt, pocket).has_value());
    // The ones that do not reach as far do not count, and a title further out than the band has it alone.
    const Rect stacked[] = {{12.0, 0.0, 60.0, 20.0}, {12.0, 24.0, 376.0, 30.0}};
    CHECK(ScrollPocketPaletteOf(stacked, std::nullopt, pocket) == ScrollPocketPalette{24.0, 54.0});
    CHECK_FALSE(ScrollPocketPaletteOf(whole, Rect{20.0, 40.0, 50.0, 16.0}, pocket).has_value());
}
