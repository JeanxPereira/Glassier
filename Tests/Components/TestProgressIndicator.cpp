#include <Glassier/Components/ProgressIndicator.h>

#include <doctest/doctest.h>

using namespace Glassier::Components;

TEST_CASE("ProgressIndicator: the pill squashes at or under the bar's height, the retarget keeps the running beginTime") {
    CHECK(ProgressPillEndFor(0.02, 200.0, 8.0).width == 8.0);
    CHECK(ProgressPillEndFor(0.02, 200.0, 8.0).scaleX == 0.6);
    CHECK(ProgressPillEndFor(0.04, 200.0, 8.0).scaleX == 0.6);
    CHECK(ProgressPillEndFor(0.5, 200.0, 8.0).width == 100.0);
    CHECK(ProgressPillEndFor(0.5, 200.0, 8.0).scaleX == 1.0);
    const ProgressPillAnimation first = ProgressRetarget(nullptr, 0.0, 0.5, 200.0, 8.0, 10.0);
    CHECK(first.begin == 10.0);
    const ProgressPillAnimation second = ProgressRetarget(&first, 0.5, 1.0, 200.0, 8.0, 10.3);
    CHECK(second.begin == 10.0);
    CHECK(second.from.width == 100.0);
    CHECK(ProgressPillAt(second, 10.5).width == doctest::Approx(200.0));
    // The transform runs linear: halfway through, halfway between the squash and the identity.
    CHECK(ProgressPillAt(first, 10.25).scaleX == doctest::Approx(0.8));
}

TEST_CASE("ProgressIndicator: the indeterminate sweep's halves and its 0.83 s cycle held to 0.95 s") {
    const IndeterminateFrame start = IndeterminateAt(0.0, 280.0, 8.0);
    CHECK_FALSE(start.mirrored);
    CHECK(start.pillX == doctest::Approx(4.0 - 48.0));
    CHECK(start.scaleX == doctest::Approx(0.6));
    CHECK(start.gradientWidth == doctest::Approx(IndeterminateBaseWidth));
    CHECK(start.fade == doctest::Approx(1.0));
    const IndeterminateFrame held = IndeterminateAt(0.9, 280.0, 8.0);
    CHECK(held.pillX == doctest::Approx(276.0));
    CHECK(held.gradientWidth == doctest::Approx(IndeterminateBaseWidth));
    CHECK(IndeterminateAt(0.4, 280.0, 8.0).fade == doctest::Approx(0.0));
    CHECK(IndeterminateAt(1.0, 280.0, 8.0).mirrored);
    CHECK_FALSE(IndeterminateAt(1.95, 280.0, 8.0).mirrored);
}

TEST_CASE("ProgressIndicator: the spinner's frame, 30 a second over its 24") {
    CHECK(SpinnerFrameAt(0.0, 24) == 0);
    CHECK(SpinnerFrameAt(0.05, 24) == 1);
    CHECK(SpinnerFrameAt(0.8, 24) == 0);
    CHECK(SpinnerFrameAt(0.79, 24) == 23);
}
