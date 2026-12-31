#include <Glassier/Components/ImageWell.h>
#include <Glassier/Components/Ruler.h>

#include <doctest/doctest.h>

#include <vector>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("Ruler: an inch is cut in halves while its ticks are more than 5 apart, the shorter the finer") {
    const RulerHashes hashes = RulerHashesOf(RulerUnit::Inches, 1.0);
    CHECK(hashes.spacing == 9.0);
    CHECK(hashes.interval == 8);
    REQUIRE(hashes.lengths.size() == 8);
    CHECK(hashes.lengths[0] == 0.5);
    CHECK(hashes.lengths[4] == doctest::Approx(0.5 - 0.25 / 3.0));
    CHECK(hashes.lengths[1] == doctest::Approx(0.25));
    CHECK(hashes.lengths[1] == hashes.lengths[7]);
}

TEST_CASE("Ruler: a unit too small for its ticks or its numbers is taken several at a time") {
    const RulerHashes points = RulerHashesOf(RulerUnit::Points, 1.0);
    CHECK(points.spacing == 10.0);
    CHECK(points.interval == 10);
    CHECK(points.lengths == std::vector<double>{0.5});
    const RulerHashes half = RulerHashesOf(RulerUnit::Inches, 0.5);
    CHECK(half.interval * half.spacing == 72.0);
}

TEST_CASE("ImageWell: a picture is brought down to the well, and up only when that is asked") {
    const Rect in{8.0, 8.0, 100.0, 50.0};
    CHECK(ImageFrame({200.0, 200.0}, in, ImageScaling::ProportionallyDown) == Rect{33.0, 8.0, 50.0, 50.0});
    CHECK(ImageFrame({20.0, 10.0}, in, ImageScaling::ProportionallyDown) == Rect{48.0, 28.0, 20.0, 10.0});
    CHECK(ImageFrame({20.0, 10.0}, in, ImageScaling::ProportionallyUpOrDown) == in);
    CHECK(ImageFrame({20.0, 20.0}, in, ImageScaling::AxesIndependently) == in);
    CHECK(ImageFrame({200.0, 100.0}, in, ImageScaling::None) == Rect{-42.0, -17.0, 200.0, 100.0});
}
