// Where letters go through an underline, and the line parted around them (Text/Crossings.h).
#include <Glassier/Text/Crossings.h>

#include <doctest/doctest.h>

#include <initializer_list>
#include <utility>
#include <vector>

using namespace Glassier;
using Glassier::Text::GlyphCrossings;
using Glassier::Text::PartedLine;
using Material::PathSegment;
using Places = std::vector<std::pair<double, double>>;

namespace {

// A contour of straight lines, y down, closed as a font's are.
void Add(std::vector<PathSegment>& path, std::initializer_list<Point> points) {
    bool first = true;
    for (const Point& p : points) path.push_back({first ? PathSegment::Kind::Move : PathSegment::Kind::Line, {p, {}, {}}}), first = false;
    path.push_back({PathSegment::Kind::Line, {*points.begin(), {}, {}}});
}

// An intercept is taken a little inside the edge.
void CheckPlaces(const Places& places, const Places& expected) {
    REQUIRE(places.size() == expected.size());
    for (std::size_t i = 0; i < places.size(); ++i) {
        CHECK(places[i].first == doctest::Approx(expected[i].first));
        CHECK(places[i].second == doctest::Approx(expected[i].second));
    }
}

} // namespace

TEST_CASE("GlyphCrossings: a stem that goes through is one place, and a letter that stays over the band none") {
    std::vector<PathSegment> stem, over;
    Add(stem, {{2, -10}, {4, -10}, {4, 5}, {2, 5}});
    Add(over, {{0, -10}, {4, -10}, {4, 0}, {0, 0}});
    CheckPlaces(GlyphCrossings(stem, 1.0, 2.0), {{2.0, 4.0}});
    CheckPlaces(GlyphCrossings(over, 1.0, 2.0), {});
}

TEST_CASE("GlyphCrossings: two stems are two places, and one where a tail joins them under the band") {
    std::vector<PathSegment> two, joined;
    Add(two, {{0, -10}, {1, -10}, {1, 5}, {0, 5}}), Add(two, {{8, -10}, {9, -10}, {9, 5}, {8, 5}});
    Add(joined, {{0, -10}, {1, -10}, {1, 4}, {8, 4}, {8, -10}, {9, -10}, {9, 5}, {0, 5}});
    CheckPlaces(GlyphCrossings(two, 1.0, 2.0), {{0.0, 1.0}, {8.0, 9.0}});
    CheckPlaces(GlyphCrossings(joined, 1.0, 2.0), {{0.0, 9.0}});
}

TEST_CASE("GlyphCrossings: a tail that ends within the band is as wide as it is there") {
    std::vector<PathSegment> comma;
    Add(comma, {{0, 0}, {4, 0}, {2, 3}});   // a point under the band
    CheckPlaces(GlyphCrossings(comma, 1.0, 2.0), {{2.0 / 3.0, 10.0 / 3.0}});
}

TEST_CASE("PartedLine: as far from a letter as it is thick, without its shortest pieces") {
    CHECK(PartedLine({}, 20.0, 1.0) == Places{{0.0, 20.0}});
    CHECK(PartedLine({{5.0, 7.0}}, 20.0, 1.0) == Places{{0.0, 4.0}, {8.0, 20.0}});
    CHECK(PartedLine({{1.5, 7.0}, {9.5, 11.0}}, 12.5, 1.0) == Places{});
}
