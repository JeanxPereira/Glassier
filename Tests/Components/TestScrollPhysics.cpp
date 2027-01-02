// The scroll physics (Components/ScrollPhysics): the wheel's line scroll, the rubber band's stretch curve and its snap back,
// AppKit's, headless.
#include <Glassier/Runtime/ScrollPhysics.h>

#include <doctest/doctest.h>

#include <cmath>
#include <initializer_list>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("scroll physics: a wheel notch is lines, a line is 10 points, a positive wheel delta scrolls up") {
    CHECK(WheelLinesOf(120, 3) == doctest::Approx(3.0));
    CHECK(WheelLinesOf(-240, 3) == doctest::Approx(-6.0));
    CHECK(WheelLinesOf(30, 3) == doctest::Approx(0.75));
    CHECK_FALSE(WheelIsPrecise(120));
    CHECK_FALSE(WheelIsPrecise(-360));
    CHECK(WheelIsPrecise(30));
    CHECK(WheelIsPrecise(-7));
    // _scrollView:discreteScrollWithEvent: moves the clip origin by -scrollingDeltaY * verticalLineScroll (10) in a flipped view.
    CHECK(DiscreteScrollDelta(1.0) == -10.0);
    CHECK(DiscreteScrollDelta(-3.0) == 30.0);
}

TEST_CASE("scroll physics: the stretch is a hyperbola of the pull, never reaching the viewport's length") {
    const double length = 180.0;
    CHECK(RubberbandStretch(0.0, length) == 0.0);
    // length * (1 - 1 / (0.55 * input / length + 1))
    CHECK(RubberbandStretch(100.0, length) == doctest::Approx(180.0 * (1.0 - 1.0 / (0.55 * 100.0 / 180.0 + 1.0))));
    CHECK(RubberbandStretch(-100.0, length) == doctest::Approx(-RubberbandStretch(100.0, length)));
    CHECK(RubberbandStretch(1.0e9, length) < length);
    CHECK(RubberbandStretch(200.0, length) > RubberbandStretch(100.0, length));
    // The inverse takes a stretch back to the pull that made it.
    for (const double input : {1.0, 10.0, 55.5, 400.0})
        CHECK(RubberbandInput(RubberbandStretch(input, length), length) == doctest::Approx(input));
    CHECK(RubberbandInput(RubberbandStretch(-30.0, length), length) == doctest::Approx(-30.0));
}

TEST_CASE("scroll physics: the snap back is exp(-stiffness t / period) of the stretch, ended under a point") {
    CHECK(ElasticDeltaForTimeDelta(40.0, 0.0, 0.0) == 40.0);
    CHECK(ElasticDeltaForTimeDelta(40.0, 0.0, 0.1) == doctest::Approx(40.0 * std::exp(-20.0 * 0.1 / 1.6)));
    // The velocity adds t * v * 0.31 before the decay, clamped to 20000.
    CHECK(ElasticDeltaForTimeDelta(40.0, 100.0, 0.1) == doctest::Approx(std::exp(-20.0 * 0.1 / 1.6) * (40.0 - 0.1 * 100.0 * 0.31)));
    CHECK(ElasticDeltaForTimeDelta(40.0, 1.0e9, 0.1) == doctest::Approx(std::exp(-20.0 * 0.1 / 1.6) * (40.0 - 0.1 * 20000.0 * 0.31)));
}

TEST_CASE("scroll physics: lines move the offset, held to the content's ends") {
    ScrollPhysics scroll;
    scroll.SetGeometry(180.0, 1000.0);
    CHECK(scroll.Offset() == 0.0);
    scroll.ScrollLines(-3.0); // the wheel towards the user: the content moves up
    CHECK(scroll.Offset() == 30.0);
    scroll.ScrollLines(1.0);
    CHECK(scroll.Offset() == 20.0);
    scroll.ScrollLines(100.0);
    CHECK(scroll.Offset() == 0.0);
    CHECK(scroll.Stretch() == 0.0);
    scroll.ScrollLines(-1000.0);
    CHECK(scroll.Offset() == 820.0);
    CHECK(scroll.Stretch() == 0.0);
}

TEST_CASE("scroll physics: a geometry that shrinks holds the offset in; content that fits does not scroll") {
    ScrollPhysics scroll;
    scroll.SetGeometry(180.0, 1000.0);
    scroll.SetOffset(500.0);
    CHECK(scroll.Offset() == 500.0);
    scroll.SetGeometry(180.0, 400.0);
    CHECK(scroll.Offset() == 220.0);
    scroll.SetGeometry(180.0, 100.0);
    CHECK(scroll.Offset() == 0.0);
    scroll.ScrollLines(-5.0);
    CHECK(scroll.Offset() == 0.0);
}

TEST_CASE("scroll physics: a precise pull past the end holds 10 points back before it stretches, then stretches by the curve") {
    ScrollPhysics scroll;
    scroll.SetGeometry(180.0, 1000.0);
    scroll.SetOffset(820.0);
    scroll.ScrollPrecise(6.0, 0.0);
    CHECK(scroll.Stretch() == 0.0); // under MinimumRequiredDeltaBeforeStretch (10)
    scroll.ScrollPrecise(6.0, 0.01);
    CHECK(scroll.Stretch() == doctest::Approx(RubberbandStretch(12.0, 180.0)));
    CHECK(scroll.Offset() == 820.0);
    CHECK(scroll.Position() == doctest::Approx(820.0 + scroll.Stretch()));
    scroll.ScrollPrecise(50.0, 0.02);
    CHECK(scroll.Stretch() == doctest::Approx(RubberbandStretch(62.0, 180.0)));
    // Pulling back undoes the pull on the same curve, and what is left past the edge scrolls normally.
    scroll.ScrollPrecise(-62.0, 0.03);
    CHECK(scroll.Stretch() == 0.0);
    scroll.ScrollPrecise(-5.0, 0.04);
    CHECK(scroll.Offset() == doctest::Approx(815.0));
}

TEST_CASE("scroll physics: the same at the top, the stretch negative") {
    ScrollPhysics scroll;
    scroll.SetGeometry(180.0, 1000.0);
    scroll.ScrollPrecise(-30.0, 0.0);
    CHECK(scroll.Offset() == 0.0);
    CHECK(scroll.Stretch() == doctest::Approx(-RubberbandStretch(30.0, 180.0)));
    CHECK(scroll.Position() < 0.0);
}

TEST_CASE("scroll physics: once the input has been quiet the stretch snaps back, and the frames are wanted until it has") {
    ScrollPhysics scroll;
    scroll.SetGeometry(180.0, 1000.0);
    scroll.ScrollPrecise(-60.0, 0.0);
    const double stretch = scroll.Stretch();
    REQUIRE(stretch < 0.0);
    CHECK(scroll.Animating());
    scroll.Advance(kPullQuiet - 0.05);
    CHECK(scroll.Stretch() == stretch);
    scroll.Advance(kPullQuiet);   // the snap starts here
    scroll.Advance(kPullQuiet + 0.1);
    CHECK(scroll.Stretch() == doctest::Approx(stretch * std::exp(-20.0 * 0.1 / 1.6)));
    CHECK(scroll.Animating());
    scroll.Advance(1.2);
    CHECK(scroll.Stretch() == 0.0);
    CHECK_FALSE(scroll.Animating());
    CHECK(scroll.Offset() == 0.0);
}

TEST_CASE("scroll physics: a slow pull without phases never goes back while it goes on") {
    ScrollPhysics scroll;
    scroll.SetGeometry(400.0, 1000.0);
    double before = 0.0;
    for (double t = 0.0; t < 2.0; t += 0.01) {
        if (std::fmod(t + 0.001, 0.2) < 0.01) scroll.ScrollPrecise(-15.0, t);
        scroll.Advance(t);
        CHECK(scroll.Stretch() <= before);
        before = scroll.Stretch();
    }
    CHECK(before < 0.0);
}

TEST_CASE("scroll physics: what still comes the same way during the snap does not pull again, and the other way or a pause does") {
    ScrollPhysics scroll;
    scroll.SetGeometry(400.0, 1000.0);
    scroll.ScrollPrecise(-60.0, 0.0);
    double before = scroll.Stretch();
    for (double t = 0.01; t < 1.5; t += 0.01) {   // the end of a flick, too little to go on pulling
        scroll.ScrollPrecise(-0.01, t), scroll.Advance(t);
        CHECK(scroll.Stretch() >= before - 0.5);
        before = scroll.Stretch();
    }
    CHECK(before == 0.0);
    scroll.ScrollPrecise(-60.0, 1.55);
    CHECK(scroll.Stretch() == 0.0);
    scroll.ScrollPrecise(20.0, 1.6);
    CHECK(scroll.Offset() == doctest::Approx(20.0));
    scroll.ScrollPrecise(-80.0, 2.0);
    CHECK(scroll.Stretch() < 0.0);
}
