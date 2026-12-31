// The popover's contour (CoreUI\PopoverPathGeometry26B131.md): the arrow's arcs against the note's arithmetic, and the welded contour's inside.
#include <Glassier/Material/PopoverPath.h>
#include <Glassier/Render/PathField.h>

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

using namespace Glassier;
using namespace Glassier::Material;

TEST_CASE("PopoverPath: the arrow's arcs are CoreGraphics' tangent arcs") {
    const double w = 27.5, h = 13.0, a = w * 0.5 - 0.08 * h;
    const std::vector<Cubic> fillet = CGArcToPoint({0.0, w * 0.5 + 1.0}, {0.0, a}, {-h, 0.0}, 0.6 * h);
    REQUIRE(fillet.size() == 1);
    CHECK(fillet[0].p0.x == doctest::Approx(0.0).epsilon(1e-9));
    CHECK(fillet[0].p0.y == doctest::Approx(15.99252).epsilon(1e-6));
    CHECK(fillet[0].c1.y == doctest::Approx(13.89333).epsilon(1e-6));
    CHECK(fillet[0].c2.x == doctest::Approx(-0.84613).epsilon(1e-5));
    CHECK(fillet[0].c2.y == doctest::Approx(11.88275).epsilon(1e-6));
    CHECK(fillet[0].p3.x == doctest::Approx(-2.34713).epsilon(1e-5));
    CHECK(fillet[0].p3.y == doctest::Approx(10.41523).epsilon(1e-6));
    // The tip turns 91.29 degrees: a quarter, then the remainder.
    const std::vector<Cubic> tip = CGArcToPoint(fillet[0].p3, {-h, 0.0}, {0.0, -a}, 0.42 * h);
    REQUIRE(tip.size() == 2);
    CHECK(tip[0].p0.x == doctest::Approx(-9.00682).epsilon(1e-5));
    CHECK(tip[0].p0.y == doctest::Approx(3.9041).epsilon(1e-5));
    CHECK(tip[0].c1.x == doctest::Approx(-11.16299).epsilon(1e-5));
    CHECK(tip[0].c2.y == doctest::Approx(-1.66084).epsilon(1e-5));
    CHECK(tip[0].p3.x == doctest::Approx(-9.09391).epsilon(1e-5));
    CHECK(tip[0].p3.y == doctest::Approx(-3.81701).epsilon(1e-5));
    CHECK(tip[1].p3.y == doctest::Approx(-3.9041).epsilon(1e-5));
}

TEST_CASE("PopoverPath: the contour holds the body and the arrow, on each side and beside a corner") {
    const Rect frame{100.0, 50.0, 226.0, 146.0};
    const auto inside = [&](PopoverEdge edge, double position, Point p) {
        const std::vector<PathSegment> path = PopoverPath(frame, edge, position);
        return Render::PathWinding(Render::FlattenPath(path, 2.0), p) != 0;
    };
    // The arrow's rounded apex is 2.352 short of the frame's edge.
    CHECK(inside(PopoverEdge::Top, 113.0, {213.0, 53.0}));
    CHECK_FALSE(inside(PopoverEdge::Top, 113.0, {213.0, 52.0}));
    CHECK_FALSE(inside(PopoverEdge::Top, 113.0, {180.0, 58.0}));
    CHECK(inside(PopoverEdge::Top, 113.0, {213.0, 120.0}));
    CHECK(inside(PopoverEdge::Bottom, 113.0, {213.0, 193.0}));
    CHECK_FALSE(inside(PopoverEdge::Bottom, 113.0, {213.0, 53.0}));
    CHECK(inside(PopoverEdge::Left, 73.0, {103.0, 123.0}));
    CHECK(inside(PopoverEdge::Right, 73.0, {323.0, 123.0}));
    CHECK_FALSE(inside(PopoverEdge::Right, 73.0, {103.0, 123.0}));
    // From the top for a side arrow: an arrow a quarter down is not at three quarters.
    CHECK(inside(PopoverEdge::Left, 40.0, {103.0, 90.0}));
    CHECK_FALSE(inside(PopoverEdge::Left, 40.0, {103.0, 156.0}));
    // The position clamped to half the arrow's width from the frame's end: the arrow welded into the corner.
    CHECK(inside(PopoverEdge::Top, 0.0, {113.75, 54.0}));
    CHECK(inside(PopoverEdge::Top, 0.0, {125.0, 70.0}));
    CHECK_FALSE(inside(PopoverEdge::Top, 0.0, {104.0, 82.0}));
    CHECK(inside(PopoverEdge::Top, 1000.0, {312.25, 54.0}));
    // No arrow: the body alone.
    CHECK(inside(PopoverEdge::None, 0.0, {213.0, 120.0}));
    CHECK_FALSE(inside(PopoverEdge::None, 0.0, {213.0, 58.0}));
}
