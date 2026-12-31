// The level indicator's rules: which colour a value has, the parts of a tiered bar, what a press sets, the longer marks, the keys.
#include <Glassier/Components/LevelIndicator.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("LevelIndicator: a value's colour, for a range that is worse as it rises and for one that is worse as it falls") {
    CHECK(LevelOf(90, 0, 0) == Level::Normal);
    CHECK(LevelOf(59, 60, 80) == Level::Normal);
    CHECK(LevelOf(60, 60, 80) == Level::Warning);
    CHECK(LevelOf(80, 60, 80) == Level::Critical);
    CHECK(LevelOf(41, 40, 20) == Level::Normal);
    CHECK(LevelOf(40, 40, 20) == Level::Warning);
    CHECK(LevelOf(20, 40, 20) == Level::Critical);
}

TEST_CASE("LevelIndicator: a tiered bar has a part for each level it passes") {
    const LevelIndicatorOptions options{.warning = 60, .critical = 80, .tiered = true};
    const std::vector<LevelZone> all = LevelZones(90, options, 200);
    REQUIRE(all.size() == 3);
    CHECK(all[0].to == 120.0);
    CHECK(all[1].to == 160.0);
    CHECK(all[2].to == 180.0);
    CHECK(all[2].level == Level::Critical);
    const std::vector<LevelZone> one = LevelZones(30, options, 200);
    REQUIRE(one.size() == 1);
    CHECK(one[0].to == 60.0);
    CHECK(one[0].level == Level::Normal);
}

TEST_CASE("LevelIndicator: a press sets the value where it is, a whole one for segments and stars") {
    CHECK(LevelAt(50, 200, {}) == 25.0);
    CHECK(LevelAt(-5, 200, {}) == 0.0);
    const LevelIndicatorOptions stars{.style = LevelIndicatorStyle::Rating};
    CHECK(LevelAt(25, 60, stars) == 3.0);
    CHECK(LevelAt(70, 60, stars) == 5.0);
}

TEST_CASE("LevelIndicator: the longer marks are spread over the others") {
    CHECK(LevelTickIsMajor(0, 11, 3));
    CHECK(LevelTickIsMajor(5, 11, 3));
    CHECK_FALSE(LevelTickIsMajor(4, 11, 3));
    CHECK(LevelTickIsMajor(0, 11, 1));
    CHECK_FALSE(LevelTickIsMajor(3, 11, 1));
}
