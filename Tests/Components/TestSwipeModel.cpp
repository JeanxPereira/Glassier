#include "Components/SwipeActions/SwipeModel.h"

#include <doctest/doctest.h>

using namespace Glassier::Components;

namespace {

// A row of 400 with two buttons of 50 each at its right, and one at its left that does nothing at the end.
SwipeModel Row(bool destructive) {
    SwipeModel model;
    model.SetGeometry(400.0, {40.0, 1, false, false}, {100.0, 2, true, destructive});
    return model;
}
double Settle(SwipeModel& model, double now) {
    while (model.Step(now)) now += 0.01;
    return now;
}

} // namespace

TEST_CASE("SwipeModel: the row follows at 0.4 and opens past the half, at rest") {
    SwipeModel model = Row(false);
    CHECK(model.Begin(-100.0, 0.0));
    CHECK(model.Offset() == doctest::Approx(-40.0));
    model.Move(-50.0, 0.1);
    CHECK(model.Offset() == doctest::Approx(-60.0));
    model.End(1.0);
    Settle(model, 1.0);
    CHECK(model.Offset() == -100.0);
    // And back to its place.
    CHECK(model.Begin(150.0, 9.0));
    model.End(10.0);
    Settle(model, 10.0);
    CHECK_FALSE(model.Shown());
}

TEST_CASE("SwipeModel: fast fingers open or close whatever shows") {
    SwipeModel model = Row(false);
    model.Begin(-10.0, 0.0), model.Move(-10.0, 0.01), model.End(0.02);
    Settle(model, 0.02);
    CHECK(model.Offset() == -100.0);
    model.Begin(1.0, 5.0), model.Move(10.0, 5.01), model.End(5.02);
    Settle(model, 5.02);
    CHECK(model.Offset() == 0.0);
}

TEST_CASE("SwipeModel: a swipe to the end does the first action, which takes the room of all") {
    for (const bool destructive : {false, true}) {
        SwipeModel model = Row(destructive);
        int done = 0;
        model.consumed = [&](bool leading) { CHECK_FALSE(leading); ++done; };
        CHECK(*model.ConsumesAt() == doctest::Approx(destructive ? 3.2 : 2.1));
        model.Begin(-250.0, 0.0);
        CHECK(model.ButtonAt(0).width == doctest::Approx(50.0));
        // All of the fingers' way there: the buttons' width at 0.4, then 230 or 350 less the width.
        model.Move(-(destructive ? 250.0 : 130.0) / 0.4 - 1.0, 0.1);
        for (int i = 0; i < 100; ++i) model.Step(0.1 + i * 0.01);
        CHECK(model.Consumed() == 1.0);
        CHECK(model.ButtonAt(1).width == 0.0);
        CHECK(model.ButtonAt(0).width == doctest::Approx(model.GroupShown()));
        CHECK(done == 0);
        model.End(1.2);
        Settle(model, 1.2);
        CHECK(done == 1);
        CHECK_FALSE(model.Shown());
    }
}

TEST_CASE("SwipeModel: a side without an action at the end is left behind at a quarter, one without buttons takes nothing") {
    SwipeModel model = Row(false);
    CHECK(model.Begin(100.0, 0.0));
    CHECK(model.Leading());
    model.Move(100.0, 0.1);
    CHECK(model.Offset() == doctest::Approx(40.0 * 1.25));
    CHECK(model.GroupShown() == doctest::Approx(40.0 + 10.0 * 0.25));
    SwipeModel bare;
    bare.SetGeometry(400.0, {}, {100.0, 1, true, true});
    CHECK_FALSE(bare.Begin(10.0, 0.0));
    CHECK(bare.Begin(-10.0, 0.0));
}
