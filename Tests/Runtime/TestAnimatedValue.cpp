// A value under more than one animation (Runtime/AnimatedValue.h) as SwiftUICore's DefaultCombiningAnimation combines them.
#include <Glassier/Runtime/AnimatedValue.h>

#include <doctest/doctest.h>

#include <cmath>

using namespace Glassier::Runtime;

TEST_CASE("EaseInOutFraction: the curve (0.42, 0, 0.58, 1), symmetric, rounded to 2^-20") {
    CHECK(EaseInOutFraction(0.0, 0.2) == 0.0);
    CHECK(EaseInOutFraction(0.1, 0.2) == 0.5);
    CHECK(EaseInOutFraction(0.2, 0.2) == 1.0);
    CHECK(EaseInOutFraction(0.3, 0.2) == 1.0);
    const double early = EaseInOutFraction(0.05, 0.2);
    CHECK(early > 0.12);
    CHECK(early < 0.14);
    CHECK(early + EaseInOutFraction(0.15, 0.2) == doctest::Approx(1.0).epsilon(1e-6));
    CHECK(early * 1048576.0 == std::round(early * 1048576.0));
}

TEST_CASE("AnimatedValue: one spring is Runtime::Spring, one easeInOut its curve, and each ends on the target") {
    AnimatedValue value(0.0);
    Spring spring({0.47, 0.7}, 0.0);
    value.SetTarget(1.0, ValueAnimation::Spring(0.47, 0.7));
    spring.SetTarget(1.0);
    double top = 0.0;
    for (int i = 0; i < 240; ++i) {
        value.Advance(1.0 / 120.0), spring.Advance(1.0 / 120.0);
        CHECK(value.Value() == spring.Value());
        top = std::max(top, value.Value());
    }
    CHECK(top > 1.02);   // damping 0.7 overshoots
    CHECK(value.Settled());
    CHECK(value.Value() == 1.0);
    value.SetTarget(3.0, ValueAnimation::EaseInOut(0.2));
    value.Advance(0.1);
    CHECK(value.Value() == 2.0);
    value.Advance(0.11);
    CHECK(value.Value() == 3.0);
    CHECK(value.Settled());
}

TEST_CASE("AnimatedValue: a later animation starts from what the earlier one shows, without a jump") {
    AnimatedValue value(0.0);
    value.SetTarget(1.0, ValueAnimation::EaseInOut(0.2));
    value.Advance(0.1);
    CHECK(value.Value() == 0.5);
    value.SetTarget(0.0, ValueAnimation::Spring(0.47, 0.7));
    CHECK(value.Value() == 0.5);
    double before = value.Value();
    for (int i = 0; i < 20; ++i) {
        value.Advance(0.005);
        CHECK(std::abs(value.Value() - before) < 0.06);
        before = value.Value();
    }
    for (int i = 0; i < 400; ++i) value.Advance(0.005);
    CHECK(value.Settled());
    CHECK(value.Value() == 0.0);
}

TEST_CASE("AnimatedValue: a spring after a running spring keeps its velocity; no animation changes at once") {
    AnimatedValue value(0.0);
    value.SetTarget(1.0, ValueAnimation::Spring(0.47, 0.7));
    for (int i = 0; i < 10; ++i) value.Advance(0.01);
    const double at = value.Value();
    value.SetTarget(0.0, ValueAnimation::Spring(0.47, 0.7));
    value.Advance(1.0 / 300.0);
    CHECK(value.Value() > at);   // still on its way up
    value.SetTarget(0.25, {});
    CHECK(value.Value() == 0.25);
    CHECK(value.Settled());
}
