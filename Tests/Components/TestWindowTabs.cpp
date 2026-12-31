#include <Glassier/Components/WindowTabs.h>

#include <doctest/doctest.h>

using namespace Glassier::Components;

TEST_CASE("WindowTabs: the tabs fill the room with a point between two, what is left over a point to each of the first") {
    // 503 / 2 is 251 and 1 is left, the point between them.
    CHECK(PlaceTabs(2, 503.0) == std::vector<TabPlace>{{0.0, 251.0}, {252.0, 251.0}});
    // 6 tabs of 1000: 166 and 4 left for 5 gaps, so 165 and five of them a point more.
    const std::vector<TabPlace> six = PlaceTabs(6, 1000.0);
    REQUIRE(six.size() == 6);
    CHECK(six[0].width == 166.0);
    CHECK(six[5].width == 165.0);
    CHECK(six[5].x + six[5].width == 1000.0);
    for (std::size_t i = 1; i < 6; ++i) CHECK(six[i].x == six[i - 1].x + six[i - 1].width + 1.0);
}

TEST_CASE("WindowTabs: the middle one of three is in the middle, and tabs under 120 are 120 and longer than the room") {
    const std::vector<TabPlace> three = PlaceTabs(3, 601.0);
    REQUIRE(three.size() == 3);
    CHECK(three[1].x * 2.0 + three[1].width == doctest::Approx(601.0).epsilon(0.002));
    CHECK(three[2].x + three[2].width == 601.0);
    const std::vector<TabPlace> many = PlaceTabs(9, 500.0);
    CHECK(many[8] == TabPlace{968.0, 120.0});
    CHECK(PlaceTabs(0, 500.0).empty());
}

TEST_CASE("WindowTabs: a dragged tab takes the place its middle is nearest") {
    const std::vector<TabPlace> places = PlaceTabs(4, 803.0);
    CHECK(TabSlotAt(places, 0.0, 200.0) == 0);
    CHECK(TabSlotAt(places, 99.0, 200.0) == 0);
    CHECK(TabSlotAt(places, 102.0, 200.0) == 1);
    CHECK(TabSlotAt(places, 900.0, 200.0) == 3);
}
