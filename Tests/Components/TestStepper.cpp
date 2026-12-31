#include <doctest/doctest.h>

#include <Glassier/Components/Stepper.h>

using namespace Glassier::Components;

TEST_CASE("Stepper: a step moves by the increment and is held at the ends") {
    StepperModel m{.value = 5.0, .minValue = 0.0, .maxValue = 10.0, .increment = 2.0, .valueWraps = false};
    CHECK(StepperStepValue(true, m) == 7.0);
    CHECK(StepperStepValue(false, m) == 3.0);
    m.value = 9.0;
    CHECK(StepperStepValue(true, m) == 10.0);
    m.value = 1.0;
    CHECK(StepperStepValue(false, m) == 0.0);
}

TEST_CASE("Stepper: a wrapping value comes round past an end") {
    StepperModel m{.value = 59.0, .minValue = 0.0, .maxValue = 59.0, .increment = 1.0, .valueWraps = true};
    CHECK(StepperStepValue(true, m) == 0.0);
    m.value = 0.0;
    CHECK(StepperStepValue(false, m) == 59.0);
    m = {.value = 9.0, .minValue = 0.0, .maxValue = 10.0, .increment = 3.0, .valueWraps = true};
    CHECK(StepperStepValue(true, m) == 0.0);
}

TEST_CASE("Stepper: the halves step while short of their end, always when wrapping") {
    StepperModel m{.value = 10.0, .minValue = 0.0, .maxValue = 10.0, .valueWraps = false};
    CHECK_FALSE(StepperCanIncrement(m));
    CHECK(StepperCanDecrement(m));
    CHECK_FALSE(StepperStepChangesValue(true, m));
    m.valueWraps = true;
    CHECK(StepperCanIncrement(m));
}
