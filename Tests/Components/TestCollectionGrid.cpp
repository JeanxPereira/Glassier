#include "Components/CollectionGrid/Geometry.h"
#include "Components/Hosting/ExtensionLayers.h"

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Components;

namespace {

//@own: 10 items, 3 to a line of 340
CollectionGeometry Ten(bool rightToLeft = false) { return {std::vector<CollectionExtent>{{10}}, 340.0, {.itemSize = {100.0, 50.0}}, rightToLeft}; }

//@own: 4 items under a header of 30, none, and 2 over a footer of 20
CollectionGeometry Parted() { return {std::vector<CollectionExtent>{{4, 30.0}, {0, 30.0}, {2, 30.0, 20.0}}, 340.0, {.itemSize = {100.0, 50.0}}, false}; }

} // namespace

TEST_CASE("Collection: an arrow goes to the nearest item that way and does not go round a line's end") {
    const CollectionGeometry grid = Ten();
    CHECK(grid.Next(1, CollectionDirection::Right) == 2);
    CHECK(!grid.Next(2, CollectionDirection::Right));
    CHECK(!grid.Next(3, CollectionDirection::Left));
    CHECK(grid.Next(4, CollectionDirection::Down) == 7);
    CHECK(grid.Next(4, CollectionDirection::Up) == 1);
    CHECK(!grid.Next(1, CollectionDirection::Up));
    // Nothing under it in the last line, which has one item: that one.
    CHECK(grid.Next(8, CollectionDirection::Down) == 9);
    CHECK(!grid.Next(9, CollectionDirection::Down));
    CHECK(Ten(true).Next(1, CollectionDirection::Left) == 2);
}

TEST_CASE("Collection: a line's rest is between its items, the last line stands under the others, and one that is alone is in the middle") {
    const CollectionGeometry wide(std::vector<CollectionExtent>{{5}}, 380.0, {.itemSize = {100.0, 50.0}}, false);
    CHECK(wide.Frame(0) == Rect{10.0, 10.0, 100.0, 50.0});
    CHECK(wide.Frame(1).x == 140.0);
    CHECK(wide.Frame(2).x == 270.0);
    CHECK(wide.Frame(4).x == 140.0);
    CHECK(CollectionGeometry(std::vector<CollectionExtent>{{2}}, 200.0, {.itemSize = {100.0, 50.0}}, false).Frame(1) == Rect{50.0, 70.0, 100.0, 50.0});
}

TEST_CASE("Collection: a section has its header, its margins about its lines and its footer, and the arrows and drops go from one to another") {
    const CollectionGeometry grid = Parted();
    CHECK(grid.Count() == 6);
    CHECK(grid.Header(0).start == 0.0);
    CHECK(grid.Frame(0).y == 40.0);
    CHECK(grid.Frame(3).y == 100.0);
    CHECK(grid.Header(1).start == 160.0);
    CHECK(grid.Header(2).start == 210.0);
    CHECK(grid.Frame(4).y == 250.0);
    CHECK(grid.Line(2, 0).start == 250.0);
    CHECK(grid.Footer(2).start == 310.0);
    CHECK(grid.Length() == 330.0);
    CHECK(!grid.At({20.0, 220.0}));
    CHECK(grid.In({0.0, 100.0, 340.0, 200.0}) == std::vector<std::size_t>{3, 4, 5});
    CHECK(grid.Next(3, CollectionDirection::Down) == 4);
    CHECK(grid.Next(5, CollectionDirection::Up) == 3);
    const CollectionGap gap = grid.GapAt({grid.Frame(5).x + 90.0, 260.0});
    CHECK(gap.section == 2);
    CHECK(gap.to == 2);
}

TEST_CASE("Collection: a rectangle has the items it meets, and a point the one under it") {
    const CollectionGeometry grid = Ten();
    CHECK(grid.At({grid.Frame(4).x + 1.0, grid.Frame(4).y + 1.0}) == 4);
    CHECK(!grid.At({5.0, 5.0}));
    CHECK(!grid.At({grid.Frame(0).x + 1.0, grid.Frame(0).y + 55.0}));
    CHECK(grid.In({0.0, 0.0, 130.0, 80.0}) == std::vector<std::size_t>{0, 1, 3, 4});
    CHECK(grid.In({0.0, 1000.0, 10.0, 10.0}).empty());
}

TEST_CASE("Collection: a drop goes before the item whose middle is past it, or at the line's end") {
    const CollectionGeometry grid = Ten();
    const Rect f = grid.Frame(4), g = grid.Frame(5);
    CHECK(grid.GapAt({f.x + 10.0, f.y + 10.0}).to == 4);
    const CollectionGap after = grid.GapAt({f.x + 90.0, f.y + 10.0});
    CHECK(after.to == 5);
    CHECK(after.line.x + 1.0 == doctest::Approx((f.x + f.width + g.x) * 0.5));
    CHECK(grid.GapAt({339.0, f.y}).to == 6);
    CHECK(grid.GapAt({339.0, f.y}).line.y == f.y);
    CHECK(grid.GapAt({300.0, 900.0}).to == 10);
}

TEST_CASE("Collection: Shift with an arrow adds the run, and takes it away where all of it was selected") {
    CHECK(CollectionRun({1}, 1, 4) == std::set<std::size_t>{1, 2, 3, 4});
    CHECK(CollectionRun({1, 2, 3, 4}, 4, 1) == std::set<std::size_t>{1});
    CHECK(CollectionRun({0, 3, 4}, 4, 3) == std::set<std::size_t>{0, 3});
}

TEST_CASE("Background extension: a reflection is as long as the view, and one that has to go further is stretched to its far end") {
    const auto near = ReflectedParts(100.0, 40.0, false, 1.0);
    REQUIRE(near.size() == 1);
    CHECK(near[0].start == -100.0);
    CHECK(near[0].end == 0.0);
    const auto far = ReflectedParts(100.0, 250.0, true, 1.0);
    REQUIRE(far.size() == 10);
    CHECK(far.front().start == 100.0);
    CHECK(far.front().to == 100.0);
    CHECK(far.back().end == 350.0);
    CHECK(far.back().from == 0.0);
    for (std::size_t i = 1; i < far.size(); ++i) CHECK(far[i].start == far[i - 1].end);
}

TEST_CASE("Background extension: the blur begins at the view's edge and is whole a tenth of its length away") {
    const Runtime::DrawEffect::Reach reach{.top = 50.0, .left = 200.0};
    CHECK(ExtensionBlurAt(50.0, 50.0, {100.0, 100.0}, reach) == 0.0);
    CHECK(ExtensionBlurAt(-5.0, 50.0, {100.0, 100.0}, reach) == doctest::Approx(0.5));
    CHECK(ExtensionBlurAt(-10.0, 50.0, {100.0, 100.0}, reach) == 1.0);
    CHECK(ExtensionBlurAt(-5.0, -5.0, {100.0, 100.0}, reach) == doctest::Approx(0.75));
    CHECK(ExtensionBlurAt(105.0, 50.0, {100.0, 100.0}, reach) == 0.0);
}
