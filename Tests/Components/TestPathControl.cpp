#include <Glassier/Components/PathControl.h>

#include <doctest/doctest.h>

using namespace Glassier::Components;
using Widths = std::vector<double>;

TEST_CASE("PathControl: the middle places give way first, from the widest down, then the first, then the last but one") {
    const Widths whole{100, 80, 120, 60, 90}, least{30, 30, 30, 30, 30};
    CHECK(PathWidths(whole, least, 500) == whole);
    CHECK(PathWidths(whole, least, 430) == Widths{100, 80, 100, 60, 90});
    CHECK(PathWidths(whole, least, 390) == Widths{100, 70, 70, 60, 90});
    CHECK(PathWidths(whole, least, 270) == Widths{60, 30, 30, 60, 90});
    CHECK(PathWidths(whole, least, 220) == Widths{30, 30, 30, 40, 90});
    CHECK(PathWidths(whole, least, 50) == Widths{30, 30, 30, 30, 90});   // the last one never
}

TEST_CASE("PathControl: the place under the pointer is whole, the others as they were") {
    const Widths whole{100, 80, 120, 60, 90}, least{30, 30, 30, 30, 30};
    CHECK(PathWidths(whole, least, 220, 2) == Widths{30, 30, 120, 40, 90});
}

TEST_CASE("PathControl: two places have nothing between them to give way") {
    CHECK(PathWidths({100, 80}, {30, 30}, 120) == Widths{40, 80});
    CHECK(PathWidths({100}, {30}, 50) == Widths{100});
    CHECK(PathWidths({}, {}, 50).empty());
}
