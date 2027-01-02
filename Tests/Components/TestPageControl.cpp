#include <Glassier/Components/PageControl.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Components;

namespace {
// Dots of 8 with 8 between them: a page every 16 points.
PageDots Dots(int count, int room) { return {count, 8.0, 28.0 + room * 16.0 - 8.0}; }
} // namespace

TEST_CASE("PageControl: with room for all of them the dots stay and are whole") {
    const PageDots dots = Dots(5, 5);
    CHECK(dots.Visible() == 5);
    for (int page = 0; page < 5; ++page) {
        CHECK(dots.Start(0.0, page) == 0.0);
        CHECK(dots.Scale(page, 0.0) == doctest::Approx(1.0).epsilon(0.001));
    }
}

TEST_CASE("PageControl: the window of dots follows the page and keeps two beside it") {
    const PageDots dots = Dots(20, 8);
    CHECK(dots.Visible() == 8);
    CHECK(dots.Start(0.0, 5) == 0.0);
    CHECK(dots.Start(0.0, 6) == 1.0);
    CHECK(dots.Start(1.0, 5) == 1.0);
    CHECK(dots.Start(5.0, 6) == 4.0);
    CHECK(dots.Start(0.0, 19) == 12.0);
    CHECK(dots.Scale(1, 1.0) < dots.Scale(2, 1.0));
    CHECK(dots.Scale(2, 1.0) < dots.Scale(4, 1.0));
    CHECK(dots.Scale(9, 1.0) == doctest::Approx(0.0));
}

TEST_CASE("PageControl: a tap goes to its side of the current dot, and the next one keeps the way") {
    const PageDots dots = Dots(5, 5);
    PageControlModel model;
    const double x = dots.Center(2, 0.0) + 10.0;
    model.Down(x, dots, 2, false, 0.0);
    CHECK(model.Up() == 3);
    model.Down(x, dots, 3, false, 0.3);   // the dot is past the finger now
    CHECK(model.Up() == 4);
    model.Down(x, dots, 4, false, 2.0);
    CHECK(model.Up() == 3);
    model.Down(dots.Center(4, 0.0), dots, 1, true, 4.0);
    CHECK(model.Up() == 4);
}

TEST_CASE("PageControl: two pages change places wherever the tap is") {
    const PageDots dots = Dots(2, 5);
    PageControlModel model;
    model.Down(0.0, dots, 0, false, 0.0);
    CHECK(model.Up() == 1);
}

TEST_CASE("PageControl: a held finger scrubs from the current dot, and a fast one goes to the end") {
    const PageDots dots = Dots(5, 5);
    PageControlModel model;
    model.Down(dots.Center(0, 0.0), dots, 1, false, 0.0);
    CHECK(model.Due(10.0) == doctest::Approx(10.15));
    CHECK_FALSE(model.Move(dots.Center(0, 0.0) + 10.0, 0.1));
    CHECK_FALSE(model.Due(10.2));
    CHECK(model.Scrubbing());
    CHECK(model.Move(dots.Center(1, 0.0) + 2.0, 1.0) == 2);
    CHECK_FALSE(model.Up());

    model.Down(dots.Center(0, 0.0), dots, 0, false, 5.0);
    model.Due(20.0), model.Due(20.2);
    for (int i = 1; i <= 4; ++i) model.Move(dots.Center(0, 0.0) + i * 12.0, 5.0 + i * 0.01);
    CHECK(model.Up() == 4);
}
