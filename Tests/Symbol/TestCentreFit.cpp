// CoreUI's centring of a symbol in an encapsulation shape: a glyph centred and symmetric stays put, one crowding an edge moves
// away from it.
#include "Symbol/CentreFit.h"

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

using namespace Glassier;

namespace {

std::vector<Point> Square(double x, double y, double side) {
    return {{x, y}, {x + side, y}, {x + side, y + side}, {x, y + side}};
}

} // namespace

TEST_CASE("CentreFit: a symmetric glyph on the centre is not moved") {
    const Point offset = Symbol::EncapsulationOffset(Square(7, 7, 10), {0, 0, 24, 24}, 24 * 0.26, true, true);
    CHECK(std::abs(offset.x) < 0.01);
    CHECK(std::abs(offset.y) < 0.01);
}

TEST_CASE("CentreFit: a glyph crowding the left edge moves right, and only on the axes asked") {
    const std::vector<Point> glyph = Square(3, 7, 10);
    const Point both = Symbol::EncapsulationOffset(glyph, {0, 0, 24, 24}, 24 * 0.26, true, true);
    CHECK(both.x > 0.0);
    CHECK(std::abs(both.y) < both.x * 0.05);
    const Point none = Symbol::EncapsulationOffset(glyph, {0, 0, 24, 24}, 24 * 0.26, false, false);
    CHECK(none.x == 0.0);
    CHECK(none.y == 0.0);
}

TEST_CASE("CentreFit: the hull drops interior points") {
    const std::vector<Point> points {{0, 0}, {4, 0}, {4, 4}, {0, 4}, {2, 2}, {1, 3}};
    CHECK(Symbol::ConvexHull(points).size() == 4);
}
