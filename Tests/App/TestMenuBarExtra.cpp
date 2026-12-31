#include <GlassierApp/MenuBarExtra.h>

#include <doctest/doctest.h>

using namespace Glassier;

TEST_CASE("PlaceExtra: under the item from its leading edge, back from its trailing one at the screen's end") {
    const Rect work{0.0, 24.0, 1000.0, 776.0};
    const Rect near = App::PlaceExtra({100.0, 0.0, 30.0, 24.0}, {298.0, 200.0}, work, 2.0);
    CHECK(near.x == 100.0);
    CHECK(near.y == 26.0);
    const Rect far = App::PlaceExtra({900.0, 0.0, 30.0, 24.0}, {298.0, 200.0}, work, 2.0);
    CHECK(far.x == 930.0 - 298.0);
}

TEST_CASE("PlaceExtra: over a bar at the bottom, from the bar's edge where the item is inside it") {
    const Rect work{0.0, 0.0, 1000.0, 752.0};
    CHECK(App::PlaceExtra({700.0, 760.0, 24.0, 32.0}, {298.0, 200.0}, work, 2.0).y == 752.0 - 2.0 - 200.0);
    // Among the hidden ones, in a flyout over the bar.
    CHECK(App::PlaceExtra({700.0, 700.0, 24.0, 32.0}, {298.0, 200.0}, work, 2.0).y == 700.0 - 2.0 - 200.0);
}

TEST_CASE("PlaceExtra: a panel beside a bar at the side stays on the screen without it") {
    const Rect work{48.0, 0.0, 952.0, 800.0};
    const Rect at = App::PlaceExtra({4.0, 700.0, 40.0, 24.0}, {298.0, 200.0}, work, 2.0);
    CHECK(at.x == 48.0);
    CHECK(at.y + at.height <= 800.0);
}
