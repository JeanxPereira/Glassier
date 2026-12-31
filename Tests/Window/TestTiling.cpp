// Where a tiled window goes (Window/Tiling.h).
#include <Glassier/Window/Tiling.h>

#include <doctest/doctest.h>

#include <array>

using namespace Glassier;
using namespace Glassier::Window;
using enum Glassier::Window::TilingSection;

namespace {

struct Frame : Rect {
    Frame(const Rect& r) : Rect(r) {}
    Frame(double x, double y, double w, double h) : Rect{x, y, w, h} {}
    bool operator==(const Frame& o) const { return x == o.x && y == o.y && width == o.width && height == o.height; }
};

} // namespace

TEST_CASE("Tiling: the halves of an odd screen meet and fill it, with the spacing whole at the edges and between them") {
    const Rect area{10.0, 20.0, 1001.0, 701.0};
    CHECK(Frame(TiledFrame(Left, area, 0.0)) == Frame(Rect{10.0, 20.0, 500.0, 701.0}));
    CHECK(Frame(TiledFrame(Right, area, 0.0)) == Frame(Rect{510.0, 20.0, 501.0, 701.0}));
    CHECK(Frame(TiledFrame(BottomRight, area, 0.0)) == Frame(Rect{510.0, 370.0, 501.0, 351.0}));
    CHECK(Frame(TiledFrame(Fill, area, 0.0)) == Frame(area));
    const Rect left = TiledFrame(Left, area, 7.0), right = TiledFrame(Right, area, 7.0);
    CHECK(left.x == 17.0);
    CHECK(right.x - (left.x + left.width) == 7.0);
    CHECK(right.x + right.width == 1004.0);
}

TEST_CASE("Tiling: a window too big for its section keeps the edges of the screen it is attached to") {
    const Rect area{0.0, 0.0, 200.0, 200.0};
    CHECK(Frame(TiledFrame(BottomRight, area, 0.0, {160.0, 150.0})) == Frame(Rect{40.0, 50.0, 160.0, 150.0}));
    CHECK(Frame(TiledFrame(TopLeft, area, 0.0, {160.0, 150.0})) == Frame(Rect{0.0, 0.0, 160.0, 150.0}));
}

TEST_CASE("Tiling: the windows of an arrangement take the sections nearest them, and with too few some stay empty") {
    const Rect screen{0.0, 0.0, 1000.0, 800.0};
    const std::vector<TilingSection> quarters = TilingPlanOf(TilingPosition::Quarters).others;
    const std::array<Point, 4> windows{{{900.0, 700.0}, {100.0, 90.0}, {120.0, 600.0}, {800.0, 100.0}}};
    CHECK(AssignSections(windows, quarters, screen) == std::vector{BottomRight, TopLeft, BottomLeft, TopRight});
    CHECK(AssignSections(std::span(windows).first(1), quarters, screen) == std::vector{BottomRight});
    CHECK(AssignSections({}, quarters, screen).empty());
}
