// The stepper's press as AppKit tracks it: a step at the press with autorepeat, then after the delay and every interval while held
// over a half; without autorepeat one step at a release inside, in the half last tracked.

#include <Glassier/Components/Stepper.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("StepperTracker: autorepeat steps at the press, after 0.5 s, then every 0.1 s while over a half") {
    StepperTracker t;
    CHECK(t.Down(1, true) == std::vector<bool>{true});
    CHECK(t.Due(10.0).empty());   // the timer starts at the first frame after the press
    CHECK(t.Next() == doctest::Approx(10.5));
    CHECK(t.Due(10.49).empty());
    CHECK(t.Due(10.5) == std::vector<bool>{true});
    CHECK(t.Due(10.75) == std::vector<bool>{true, true});
    t.Drag(0);   // off both halves: the timer runs on, no step
    CHECK(t.Due(10.85).empty());
    t.Drag(2);   // over the down half: the steps go down
    CHECK(t.Due(10.95) == std::vector<bool>{false});
    CHECK(t.Up(true, true).empty());
    CHECK_FALSE(t.Next().has_value());
}

TEST_CASE("StepperTracker: without autorepeat one step at a release inside, in the half last tracked") {
    StepperTracker t;
    CHECK(t.Down(2, false).empty());
    t.Drag(1);
    t.Drag(0);
    CHECK(t.Up(true, false) == std::vector<bool>{true});
    t.Down(2, false);
    CHECK(t.Up(false, false).empty());
}

TEST_CASE("Stepper: the halves are the two buttons, the gap and the divider hit neither") {
    const StepperMetrics m = StepperMetricsOf(ControlSize::Regular);
    CHECK(StepperHeight(m) == 33.0);
    CHECK(StepperHitHalf({10.0, 5.0}, m) == 1);
    CHECK(StepperHitHalf({10.0, 16.0}, m) == 0);
    CHECK(StepperHitHalf({10.0, 25.0}, m) == 2);
}
