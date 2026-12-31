#include <Glassier/Window/FullScreenTransition.h>

#include <doctest/doctest.h>

#include <cmath>

using namespace Glassier;
using namespace Glassier::Window;

// CA::Render::TimingFunction::evaluate: the x of the cubic from (0, 0) through the control points to (1, 1) is solved for its
// parameter, 8 Newton steps and then bisection, to the tolerance; the result is the y at that parameter.
TEST_CASE("timing function: the ends, the linear curve and a solved middle") {
    const TimingCurve ease{0.25, 0.0, 0.0, 1.0};
    CHECK(EvaluateTimingCurve(ease, 0.0, 1e-5) == doctest::Approx(0.0));
    CHECK(EvaluateTimingCurve(ease, 1.0, 1e-5) == doctest::Approx(1.0));
    const TimingCurve linear{0.0, 0.0, 1.0, 1.0};
    CHECK(EvaluateTimingCurve(linear, 0.37, 1e-7) == doctest::Approx(0.37).epsilon(1e-6));
    // A middle value checked by solving x(s) = 0.5 independently by bisection.
    double lo = 0.0, hi = 1.0;
    for (int i = 0; i < 200; ++i) {
        const double s = 0.5 * (lo + hi);
        const double x = 3.0 * (1 - s) * (1 - s) * s * 0.25 + s * s * s;
        (x < 0.5 ? lo : hi) = s;
    }
    const double s = 0.5 * (lo + hi);
    const double y = 3.0 * (1 - s) * s * s + s * s * s;
    CHECK(EvaluateTimingCurve(ease, 0.5, 1e-9) == doctest::Approx(y).epsilon(1e-6));
}

// AppKit\FullScreen.md "The transition AppKit draws": both frames move on (0.25, 0, 0, 1) over D; the after snapshot fades in over
// D / 2 on (0, 1, 1, 1); the before snapshot (the window with its shadow) ends at the target grown by its shadow delta scaled by
// target / window size, rounded; the after snapshot starts at the window frame and ends at the target.
TEST_CASE("full screen enter: frames and opacity over the duration") {
    const Rect window{100.0, 100.0, 400.0, 300.0};
    const Margins margins{56.0, 38.0, 56.0, 74.0}; // delta (56, 56), offset 18 down
    const Rect screen{0.0, 0.0, 1600.0, 1000.0};
    const FullScreenTransition transition{true, false, window, margins, screen, Margins{}, FullScreenTransitionDuration};

    const TransitionFrame first = transition.At(0.0);
    CHECK(first.before.frame.x == doctest::Approx(44.0));
    CHECK(first.before.frame.y == doctest::Approx(62.0));
    CHECK(first.before.frame.width == doctest::Approx(512.0));
    CHECK(first.before.frame.height == doctest::Approx(412.0));
    CHECK(first.after.frame.x == doctest::Approx(100.0));
    CHECK(first.after.frame.width == doctest::Approx(400.0));
    CHECK(first.after.opacity == doctest::Approx(0.0));
    CHECK(first.before.opacity == doctest::Approx(1.0));
    CHECK_FALSE(first.afterBelow);

    const TransitionFrame last = transition.At(FullScreenTransitionDuration);
    // k = (4, 3.333...): delta (224, 187), offset 18 x 3.333 = 60 down.
    CHECK(last.before.frame.x == doctest::Approx(-224.0));
    CHECK(last.before.frame.y == doctest::Approx(-187.0 + 60.0));
    CHECK(last.before.frame.width == doctest::Approx(1600.0 + 448.0));
    CHECK(last.before.frame.height == doctest::Approx(1000.0 + 374.0));
    CHECK(last.after.frame.x == doctest::Approx(0.0));
    CHECK(last.after.frame.width == doctest::Approx(1600.0));
    CHECK(last.after.opacity == doctest::Approx(1.0));
    CHECK(transition.Done(FullScreenTransitionDuration));
    CHECK_FALSE(transition.Done(0.49));

    // The fade is over by half the duration, the frames are not.
    CHECK(transition.At(0.25).after.opacity == doctest::Approx(1.0));
    const double p = EvaluateTimingCurve({0.25, 0.0, 0.0, 1.0}, 0.5, 0.001 / 0.5);
    CHECK(transition.At(0.25).after.frame.width == doctest::Approx(400.0 + (1600.0 - 400.0) * p));
}

TEST_CASE("full screen enter, reduced: a linear cross-fade in place, the after snapshot below") {
    const Rect window{100.0, 100.0, 400.0, 300.0};
    const Margins margins{56.0, 38.0, 56.0, 74.0};
    const Rect screen{0.0, 0.0, 1600.0, 1000.0};
    const FullScreenTransition transition{true, true, window, margins, screen, Margins{}, FullScreenTransitionDuration};
    const TransitionFrame mid = transition.At(0.125);
    CHECK(mid.afterBelow);
    CHECK(mid.before.opacity == doctest::Approx(0.75));
    CHECK(mid.after.opacity == doctest::Approx(0.25));
    CHECK(mid.before.frame.width == doctest::Approx(512.0));
    CHECK(mid.after.frame.width == doctest::Approx(1600.0));
}

// Exit: the before snapshot (full screen, no shadow) goes to the windowed frame; the after snapshot (the window with its shadow)
// starts at the screen grown by its delta scaled by screen / window size and ends at the window grown by its delta.
TEST_CASE("full screen exit: the roles swapped") {
    const Rect window{100.0, 100.0, 400.0, 300.0};
    const Margins margins{56.0, 38.0, 56.0, 74.0};
    const Rect screen{0.0, 0.0, 1600.0, 1000.0};
    const FullScreenTransition transition{false, false, screen, Margins{}, window, margins, FullScreenTransitionDuration};
    const TransitionFrame first = transition.At(0.0);
    CHECK(first.before.frame.width == doctest::Approx(1600.0));
    CHECK(first.after.frame.x == doctest::Approx(-224.0));
    CHECK(first.after.frame.y == doctest::Approx(-127.0));
    const TransitionFrame last = transition.At(FullScreenTransitionDuration);
    CHECK(last.before.frame.x == doctest::Approx(100.0));
    CHECK(last.before.frame.width == doctest::Approx(400.0));
    CHECK(last.after.frame.x == doctest::Approx(44.0));
    CHECK(last.after.frame.y == doctest::Approx(62.0));
    CHECK(last.after.frame.width == doctest::Approx(512.0));
}
