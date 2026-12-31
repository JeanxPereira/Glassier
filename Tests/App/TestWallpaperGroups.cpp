#include <doctest/doctest.h>

#include <GlassierApp/WallpaperGradient.h>
#include <GlassierApp/WallpaperGroups.h>

using namespace Glassier::Components;

TEST_CASE("Wallpaper groups: WallpaperAgent's order, by kind, then sortOrder, then name") {
    const auto group = [](std::string name, WallpaperSortID id, int order = 0) {
        WallpaperGroup g;
        g.id = name, g.name = std::move(name), g.sortID = id, g.sortOrder = order;
        return g;
    };
    std::vector<WallpaperGroup> groups{group("Mine", WallpaperSortID::SystemOther), group("Colors", WallpaperSortID::Colors),
                                       group("zeta", WallpaperSortID::Albums), group("Alpha", WallpaperSortID::Albums),
                                       group("Pictures", WallpaperSortID::SystemPictures), group("Late", WallpaperSortID::Aerials, 2),
                                       group("Early", WallpaperSortID::Aerials, 1), group("Your Photos", WallpaperSortID::YourPhotos),
                                       group("Dynamic", WallpaperSortID::Dynamic), group("Other", WallpaperSortID::Other)};
    SortWallpaperGroups(groups);
    std::vector<std::string> names;
    for (const WallpaperGroup& g : groups) names.push_back(g.name);
    CHECK(names == std::vector<std::string>{"Dynamic", "Your Photos", "Early", "Late", "Pictures", "Colors", "Alpha", "zeta", "Other", "Mine"});
}

TEST_CASE("WallpaperGradientColors: the base and a colour derived by its luma, or the base twice") {
    using Glassier::Components::WallpaperGradientColors;
    const auto off = WallpaperGradientColors({0.5f, 0.2f, 0.1f, 1.0f}, false);
    CHECK(off[0].r == 0.5f);
    CHECK(off[1].r == 0.5f);
    // Black: luma 0, each channel lightened by 0.2 toward white, the base first.
    const auto black = WallpaperGradientColors({0.0f, 0.0f, 0.0f, 1.0f}, true);
    CHECK(black[0].r == 0.0f);
    CHECK(black[1].r == doctest::Approx(0.2));
    CHECK(black[1].b == doctest::Approx(0.2));
    // White: luma 1, darkened to 0.9, the derived colour first.
    const auto white = WallpaperGradientColors({1.0f, 1.0f, 1.0f, 1.0f}, true);
    CHECK(white[0].g == doctest::Approx(0.9));
    CHECK(white[1].g == 1.0f);
    // A mid colour: luma 0.2126 * 0.6 + 0.7152 * 0.4 + 0.0722 * 0.2 = 0.42808, t 0.25; red a = 0.6 - (0.42808 - 0.6) * 0.2.
    const auto mid = WallpaperGradientColors({0.6f, 0.4f, 0.2f, 1.0f}, true);
    const double a = 0.6 - (0.42808 - 0.6) * 0.2;
    CHECK(mid[1].r == doctest::Approx(a + 0.25 * (1.0 - a)).epsilon(1e-5));
}
