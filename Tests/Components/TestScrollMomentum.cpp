// The scroll gesture's momentum (Components/ScrollPhysics): the velocity filter, the momentum calculator and a view's behaviour
// over time (a flick, a flick into the end, a slow drag, a drag into the end and its snap back, a wheel notch), AppKit's, headless.
#include <Glassier/Runtime/ScrollPhysics.h>

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components;

namespace {

// A drag of `speed` points a second for `seconds`, one sample every `step` seconds, from time `start`; returns the time after it.
double Drag(ScrollPhysics& scroll, double speed, double seconds, double step, double start) {
    double now = start;
    for (int i = 0; i < static_cast<int>(seconds / step + 0.5); ++i) {
        now += step;
        scroll.ScrollGesture(speed * step, now);
    }
    return now;
}

} // namespace

TEST_CASE("scroll velocity filter: an average with weight 0.2 of delta over time, reset by a gap, a sign change or a long pause") {
    ScrollVelocityFilter filter;
    CHECK(filter.Filtered() == 0.0); // NaN reads as 0
    filter.AddDelta(10.0, 100.0);    // the first sample after a long silence only sets the clock
    CHECK(filter.Filtered() == 0.0);
    filter.AddDelta(10.0, 100.01); // 1000 points a second: no earlier average, taken whole
    CHECK(filter.Filtered() == doctest::Approx(1000.0));
    filter.AddDelta(20.0, 100.02); // 2000: 0.8 * 1000 + 0.2 * 2000
    CHECK(filter.Filtered() == doctest::Approx(1200.0));
    // Samples closer than 2 ms are ignored, and do not move the clock.
    filter.AddDelta(500.0, 100.021);
    CHECK(filter.Filtered() == doctest::Approx(1200.0));
    // A turn of direction restarts the average.
    filter.AddDelta(-5.0, 100.03);
    CHECK(filter.Filtered() == doctest::Approx(-500.0));
    // A gap over 0.2 s resets, and that sample is the new clock only.
    filter.AddDelta(-5.0, 100.5);
    CHECK(filter.Filtered() == 0.0);
    CHECK(filter.ResetIfOutOfDate(100.6) == false);
    CHECK(filter.ResetIfOutOfDate(101.0) == true);
}

TEST_CASE("scroll momentum: the destination is k (v / 4k)^(4/3) away, k 1000, rounded, and the stop takes (d / k)^(1/4) seconds") {
    // 2000 points a second: 1000 * 0.5^(4/3) = 396.85, rounded away from the origin to 397.
    const MomentumCalculator calculator(100.0, 2000.0, 10000.0, 1.0);
    CHECK(calculator.DestinationOrigin() == doctest::Approx(497.0));
    CHECK(calculator.DurationUntilStop() == doctest::Approx(std::pow(397.0 / 1000.0, 0.25)));
    CHECK(calculator.PositionAfter(0.0) == doctest::Approx(100.0));
    CHECK(calculator.PositionAfter(calculator.DurationUntilStop()) == doctest::Approx(497.0));
    CHECK(calculator.PositionAfter(calculator.DurationUntilStop() + 5.0) == doctest::Approx(497.0));
    // The distance covered is (d - k (T - t)^4) / d of the whole, so the speed is 4 k (T - t)^3: the speed it began with at 0.
    const double stop = calculator.DurationUntilStop();
    CHECK(calculator.VelocityAfter(0.0) == doctest::Approx(4000.0 * std::pow(stop, 3.0)));
    CHECK(calculator.VelocityAfter(0.0) == doctest::Approx(2000.0).epsilon(0.01));
    CHECK(calculator.VelocityAfter(stop) == doctest::Approx(0.0));
    // The other way round it mirrors.
    const MomentumCalculator up(500.0, -2000.0, 10000.0, 1.0);
    CHECK(up.DestinationOrigin() == doctest::Approx(103.0));
    // Never backwards, and slowing down.
    double last = 100.0;
    for (double t = 0.0; t <= stop; t += 0.02) {
        const double position = calculator.PositionAfter(t);
        CHECK(position >= last);
        last = position;
    }
    CHECK_FALSE(calculator.IsRubberBandingAfter(0.1));
}

TEST_CASE("scroll momentum: a flick that would run past 2 seconds ends where 2 seconds would take it, and the curve is solved again for it at the same speed") {
    const MomentumCalculator calculator(0.0, 40000.0, 1.0e9, 1.0);
    // Uncut: d = 1000 * 10^(4/3) = 21544, T = 2.15 s; cut: the position at 2 s of that curve.
    const double natural = 21544.0;
    const double cut = natural - 1000.0 * std::pow(std::pow(natural / 1000.0, 0.25) - 2.0, 4.0);
    CHECK(calculator.DestinationOrigin() == doctest::Approx(cut).epsilon(0.001));
    CHECK(calculator.DurationUntilStop() == doctest::Approx(4.0 * calculator.DestinationOrigin() / 40000.0).epsilon(0.001));
    CHECK(calculator.VelocityAfter(0.0) == doctest::Approx(40000.0).epsilon(0.001));
}

TEST_CASE("scroll momentum: a flick into the end of the content stops there and the end gives way and comes back") {
    // 4000 points a second from 700 in a content with 820 to scroll: 1000 points of travel, the end 120 away.
    const MomentumCalculator calculator(700.0, 4000.0, 820.0, 1.0);
    REQUIRE(calculator.IsRubberBandingAfter(calculator.DurationUntilStop()));
    CHECK(calculator.DestinationOrigin() == doctest::Approx(820.0));
    // Up to the end it is the plain curve, past it the end is overshot and returns on the snap back's curve.
    double peak = 0.0;
    double before = 700.0;
    bool past = false;
    for (double t = 0.0; t <= calculator.DurationUntilStop(); t += 0.005) {
        const double position = calculator.PositionAfter(t);
        if (!calculator.IsRubberBandingAfter(t)) {
            CHECK(position <= 820.0 + 1.0e-9);
            CHECK(position >= before);
        } else {
            past = true;
            peak = std::max(peak, position - 820.0);
        }
        before = position;
    }
    CHECK(past);
    CHECK(peak > 5.0);   // it overshoots by tens of points for a flick this fast
    CHECK(peak < 120.0);
    CHECK(calculator.PositionAfter(calculator.DurationUntilStop()) == doctest::Approx(820.0).epsilon(0.002));
}

TEST_CASE("scroll momentum: lifted while stretched, the snap back runs from the stretch and the speed it was pulled at") {
    // Stretched 40 points past the end at lift-off, still pulled outwards at 500 points a second.
    const MomentumCalculator calculator(860.0, 500.0, 820.0, 1.0);
    CHECK(calculator.IsRubberBandingAfter(0.0));
    CHECK(calculator.PositionAfter(0.0) == doctest::Approx(860.0));
    // E(-40, 500, t): exp(-12.5 t) * (-40 - 0.31 * 500 t), subtracted from the end.
    CHECK(calculator.PositionAfter(0.1) == doctest::Approx(820.0 + std::exp(-1.25) * (40.0 + 0.31 * 500.0 * 0.1)).epsilon(0.02));
    CHECK(calculator.PositionAfter(calculator.DurationUntilStop()) == doctest::Approx(820.0).epsilon(0.002));
}

TEST_CASE("scroll behaviour: a flick coasts on after the fingers lift, slowing down, and rests inside the content") {
    ScrollPhysics scroll;
    scroll.SetGeometry(180.0, 2000.0);
    scroll.BeginGesture(0.0);
    double now = Drag(scroll, 2000.0, 0.2, 0.008, 0.0);
    const double lifted = scroll.Offset();
    CHECK(lifted == doctest::Approx(400.0).epsilon(0.02)); // the fingers moved the content 1:1
    scroll.EndGesture(now);
    CHECK(scroll.Animating());
    std::vector<double> track;
    for (int i = 1; i <= 120; ++i) {
        scroll.Advance(now + i / 60.0);
        track.push_back(scroll.Offset());
    }
    for (std::size_t i = 1; i < track.size(); ++i) CHECK(track[i] >= track[i - 1]);
    CHECK(track.front() > lifted); // it keeps going the first frame
    // The speed falls: the first frames cover more than the last ones before the stop.
    CHECK(track[1] - track[0] > track[40] - track[39]);
    CHECK(scroll.Offset() > lifted + 100.0);
    CHECK(scroll.Offset() < 2000.0 - 180.0);
    CHECK_FALSE(scroll.Animating()); // rested after 2 seconds
    CHECK(scroll.Stretch() == 0.0);
}

TEST_CASE("scroll behaviour: a flick into the end gives way and snaps back, with no wait for a quiet period") {
    ScrollPhysics scroll;
    scroll.SetGeometry(180.0, 1000.0);
    scroll.SetOffset(700.0);
    scroll.BeginGesture(0.0);
    double now = Drag(scroll, 3500.0, 0.05, 0.008, 0.0); // 175 points: to the end and a little over
    scroll.EndGesture(now);
    double peak = 0.0;
    for (int i = 1; i <= 180; ++i) {
        scroll.Advance(now + i / 60.0);
        peak = std::max(peak, scroll.Stretch());
        CHECK(scroll.Offset() <= 820.0);
    }
    CHECK(peak > 5.0);
    CHECK(scroll.Offset() == 820.0);
    CHECK(scroll.Stretch() == 0.0);
    CHECK_FALSE(scroll.Animating());
}

TEST_CASE("scroll behaviour: a key's scroll takes a second for each 1000 points, and one sent elsewhere on its way goes on from there") {
    ScrollPhysics scroll;
    scroll.SetGeometry(180.0, 5000.0);
    scroll.GoTo(100.0);
    CHECK(scroll.Heading() == 100.0);
    scroll.Advance(1.0), scroll.Advance(1.05);
    CHECK(scroll.Offset() == doctest::Approx(50.0));
    // Half way and as fast: 550 points are left, which 0.2 seconds would take from rest, so 0.2 are left of 0.4.
    scroll.GoTo(600.0);
    CHECK(scroll.Offset() == doctest::Approx(50.0));
    CHECK(scroll.Heading() == 600.0);
    double before = scroll.Offset();
    for (int i = 1; i < 10; ++i) {
        scroll.Advance(1.05 + i * 0.02);
        CHECK(scroll.Offset() > before);
        CHECK(scroll.Offset() < 600.0);
        before = scroll.Offset();
    }
    scroll.Advance(1.2501);
    CHECK(scroll.Offset() == 600.0);
    CHECK_FALSE(scroll.Animating());
}

TEST_CASE("scroll behaviour: a slow drag follows the fingers and lets go with no coasting") {
    ScrollPhysics scroll;
    scroll.SetGeometry(180.0, 2000.0);
    scroll.BeginGesture(0.0);
    double now = Drag(scroll, 20.0, 0.5, 0.016, 0.0);
    const double lifted = scroll.Offset();
    CHECK(lifted == doctest::Approx(10.0).epsilon(0.05));
    scroll.EndGesture(now);
    scroll.Advance(now + 0.5);
    CHECK(scroll.Offset() - lifted < 1.5); // a point at most, the momentum of 20 points a second rounded
    CHECK_FALSE(scroll.Animating());
}

TEST_CASE("scroll behaviour: a pause before the fingers lift leaves no velocity to coast on") {
    ScrollPhysics scroll;
    scroll.SetGeometry(180.0, 2000.0);
    scroll.BeginGesture(0.0);
    double now = Drag(scroll, 2000.0, 0.2, 0.008, 0.0);
    const double lifted = scroll.Offset();
    now += 0.5; // the fingers rest, then lift
    scroll.EndGesture(now);
    scroll.Advance(now + 1.0);
    CHECK(scroll.Offset() == lifted);
}

TEST_CASE("scroll behaviour: a drag past the end stretches 1:1 by the curve, holds while the fingers stay, and snaps back on the lift") {
    ScrollPhysics scroll;
    scroll.SetGeometry(180.0, 1000.0);
    scroll.SetOffset(820.0);
    scroll.BeginGesture(0.0);
    double now = Drag(scroll, 300.0, 0.3, 0.016, 0.0);
    const double stretch = scroll.Stretch();
    REQUIRE(stretch > 0.0);
    // Held still for a second with the fingers down: no snap back (it waits for the lift).
    scroll.Advance(now + 1.0);
    CHECK(scroll.Stretch() == stretch);
    scroll.EndGesture(now + 1.0);
    scroll.Advance(now + 1.0 + 0.1);
    CHECK(scroll.Stretch() < stretch);
    CHECK(scroll.Stretch() > 0.0);
    scroll.Advance(now + 1.0 + 3.0);
    CHECK(scroll.Stretch() == 0.0);
    CHECK(scroll.Offset() == 820.0);
}

TEST_CASE("scroll behaviour: the fingers landing on a coasting view stop it where it is") {
    ScrollPhysics scroll;
    scroll.SetGeometry(180.0, 2000.0);
    scroll.BeginGesture(0.0);
    double now = Drag(scroll, 2000.0, 0.2, 0.008, 0.0);
    scroll.EndGesture(now);
    scroll.Advance(now + 0.2);
    const double there = scroll.Offset();
    scroll.BeginGesture(now + 0.2);
    scroll.Advance(now + 0.5);
    CHECK(scroll.Offset() == there);
    CHECK_FALSE(scroll.Animating());
}

TEST_CASE("scroll behaviour: a wheel notch scrolls by lines at once, where it does not glide, and stops a coast") {
    ScrollPhysics scroll;
    scroll.SetGeometry(180.0, 2000.0);
    scroll.BeginGesture(0.0);
    double now = Drag(scroll, 2000.0, 0.2, 0.008, 0.0);
    scroll.EndGesture(now);
    scroll.Advance(now + 0.1);
    scroll.ScrollLines(-3.0);
    const double after = scroll.Offset();
    scroll.Advance(now + 0.5);
    CHECK(scroll.Offset() == after);
    scroll.ScrollLines(-3.0);
    CHECK(scroll.Offset() == after + 30.0);
}

TEST_CASE("scroll behaviour: the notches of a wheel add up, and the content glides to where they end, never past it") {
    ScrollPhysics scroll;
    scroll.SetGeometry(180.0, 2000.0);
    scroll.GlideLines(-3.0);
    CHECK(scroll.Offset() == 0.0);
    double last = 0.0, now = 0.0;
    for (int frame = 0; frame < 120; ++frame) {
        if (frame == 6) scroll.GlideLines(-3.0);
        scroll.Advance(now += 1.0 / 60.0);
        CHECK(scroll.Offset() >= last);
        last = scroll.Offset();
    }
    CHECK(last == 60.0);
    CHECK_FALSE(scroll.Animating());
    scroll.GlideLines(30.0);
    for (int frame = 0; frame < 120; ++frame) scroll.Advance(now += 1.0 / 60.0);
    CHECK(scroll.Offset() == 0.0);
}
