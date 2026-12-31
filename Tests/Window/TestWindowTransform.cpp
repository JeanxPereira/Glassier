#include <Glassier/Window/WindowTransform.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace Glassier;
using namespace Glassier::Window;

TEST_CASE("The spring starts at 0 with the stored velocity and ends on 1") {
    for (const PerceptualSpring spring : {PerceptualSpring{0.3, 0.35, 11.5}, PerceptualSpring{0.3, 0.25, 11.5}, PerceptualSpring{0.1812, 0.0, 13.0}}) {
        CHECK(SpringSolveForInput(spring, 0.0f) == 0.0f);
        const double duration = SpringSettlingDuration(spring);
        const float input = 1e-4f;
        CHECK(SpringSolveForInput(spring, input) / (input * duration) == doctest::Approx(spring.velocity).epsilon(0.01));
        CHECK(std::fabs(SpringSolveForInput(spring, 1.0f) - 1.0f) < 0.001f);
    }
}

TEST_CASE("The order-in spring overshoots and the window's scale passes 1 and returns") {
    const TransformParameters in = OrderInParameters({480, 300}, {1920, 1080}, false);
    double peak = 0.0, last = 0.0;
    double first = 2.0;
    for (int i = 0; i <= 1000; ++i) {
        const TransformSample sample = TransformAt(TransformKind::OrderIn, in, i / 1000.0);
        if (i == 0) first = sample.scale;
        peak = std::max(peak, sample.scale);
        last = sample.scale;
        CHECK(sample.alpha == 1.0);
        CHECK(sample.blurRadius == 0.0);
    }
    CHECK(first == doctest::Approx(0.98));
    CHECK(peak > 1.0);
    CHECK(peak < 1.003);
    CHECK(last == doctest::Approx(1.0).epsilon(1e-4));
}

TEST_CASE("The order-out animation goes from scale 1 to 0.98, alpha 1 to 0 and blur 0 to 5") {
    const TransformParameters out = OrderOutParameters(false);
    double previousAlpha = 2.0, previousScale = 2.0, previousBlur = -1.0;
    for (int i = 0; i <= 1000; ++i) {
        const TransformSample sample = TransformAt(TransformKind::OrderOut, out, i / 1000.0);
        CHECK(sample.alpha <= previousAlpha);
        CHECK(sample.scale <= previousScale);
        CHECK(sample.blurRadius >= previousBlur);
        previousAlpha = sample.alpha;
        previousScale = sample.scale;
        previousBlur = sample.blurRadius;
    }
    const TransformSample start = TransformAt(TransformKind::OrderOut, out, 0.0);
    CHECK(start.scale == 1.0);
    CHECK(start.alpha == 1.0);
    CHECK(start.blurRadius == 0.0);
    const TransformSample end = TransformAt(TransformKind::OrderOut, out, 1.0);
    CHECK(end.scale == doctest::Approx(0.98).epsilon(1e-4));
    CHECK(end.alpha == doctest::Approx(0.0).epsilon(1e-3));
    CHECK(end.blurRadius == doctest::Approx(5.0).epsilon(1e-3));
}

TEST_CASE("The snap makes the scaled half extent a whole number and floors the scale at 0.001") {
    // 480 points at scale 1 and 0.98: 480 * 0.98 / 2 = 235.2, rounded to 235.
    CHECK(SnapScale(0.98, 480.0, 1.0) == doctest::Approx(0.98 * 235.0 / 235.2));
    CHECK(SnapScale(1.0, 480.0, 1.0) == 1.0);
    CHECK(SnapScale(0.0001, 480.0, 1.0) == 0.001);
    CHECK(SnapScale(0.98, 0.0, 1.0) == 0.98);
}

TEST_CASE("The animation's clock gives progress from time and ends at its duration") {
    TransformAnimation animation;
    CHECK_FALSE(animation.Running());
    animation.Start(TransformKind::OrderOut, OrderOutParameters(false), 10.0);
    CHECK(animation.Running());
    CHECK(animation.ProgressAt(10.0) == 0.0);
    CHECK(animation.ProgressAt(10.125) == doctest::Approx(0.5));
    CHECK_FALSE(animation.FinishedAt(10.2));
    CHECK(animation.FinishedAt(10.25));
    CHECK(animation.ProgressAt(11.0) == 1.0);
    animation.Restart(20.0);
    CHECK(animation.ProgressAt(20.0) == 0.0);
    animation.Stop();
    CHECK(animation.FinishedAt(20.0));
}
