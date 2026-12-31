// The Liquid Glass preview's opening peek (Components/ScrollPhysics, ScrollPeek): the content offsets by -52 under a spring and
// settles back, once, unless a scroll gesture cancels it; headless, on a given clock.
#include <Glassier/Runtime/ScrollPeek.h>

#include <doctest/doctest.h>

#include <cmath>

using namespace Glassier;
using namespace Glassier::Components;

namespace {

// The offset over time at 60 Hz from `start` for `seconds`: the lowest value and when it was.
struct Trace {
    double lowest = 0.0;
    double lowestAt = 0.0;
};

Trace Run(ScrollPeek& peek, double start, double seconds) {
    Trace trace;
    for (double t = start; t <= start + seconds; t += 1.0 / 60.0) {
        peek.Advance(t);
        if (peek.Offset() < trace.lowest) trace.lowest = peek.Offset(), trace.lowestAt = t - start;
    }
    return trace;
}

} // namespace

TEST_CASE("scroll peek: the flag is set at 0.08 s, the content goes to -52 at 1.3 s and back to 0 at 3.5 s") {
    ScrollPeek peek;
    peek.Start(100.0);
    peek.Advance(100.0);
    CHECK(peek.Flag() == 0.0);
    CHECK(peek.Offset() == 0.0);
    peek.Advance(100.1);
    CHECK(peek.Flag() == 1.0);
    peek.Advance(101.2);
    CHECK(peek.Offset() == 0.0); // not yet
    CHECK(peek.Animating());
    // The spring (response 2 s, damping 0.82) asked for -52 at 1.3 s is nearest it about 1.75 s later.
    const Trace trace = Run(peek, 101.2, 1.3);
    CHECK(trace.lowest < -45.0);
    CHECK(trace.lowest >= -60.0);
    CHECK(trace.lowestAt > 1.0);
    CHECK(peek.Offset() < -30.0); // at 2.5 s still well up
    // The return at 3.5 s; settled by 7.5 s, and the frames stop.
    Run(peek, 102.5, 5.0);
    CHECK(std::abs(peek.Offset()) < 0.5);
    CHECK_FALSE(peek.Animating());
    // It does not run again.
    peek.Start(200.0);
    peek.Advance(205.0);
    CHECK(peek.Offset() == 0.0);
    CHECK_FALSE(peek.Animating());
}

TEST_CASE("scroll peek: style 1 goes to -93") {
    ScrollPeek peek(ScrollPeek::Style::One);
    peek.Start(0.0);
    const Trace trace = Run(peek, 0.0, 3.4);
    CHECK(trace.lowest < -80.0);
}

TEST_CASE("scroll peek: a scroll phase cancels it, the offset to 0 at once and no later step moves it") {
    ScrollPeek peek;
    peek.Start(0.0);
    Run(peek, 0.0, 2.0);
    REQUIRE(peek.Offset() < -20.0);
    peek.Cancel(2.0);
    CHECK(peek.Offset() == 0.0);
    CHECK_FALSE(peek.Animating());
    Run(peek, 2.0, 5.0);
    CHECK(peek.Offset() == 0.0);
}

TEST_CASE("scroll peek: cancelled before the 1.3 s step it never goes up; the flag is a separate step and still comes") {
    ScrollPeek peek;
    peek.Start(0.0);
    peek.Cancel(0.05);
    Run(peek, 0.05, 4.0);
    CHECK(peek.Offset() == 0.0);
    CHECK(peek.Flag() == 1.0);
}

TEST_CASE("scroll peek: when the environment says so the flag is set at once and the content stays") {
    ScrollPeek peek(ScrollPeek::Style::Zero, true);
    peek.Start(0.0);
    CHECK(peek.Flag() == 1.0);
    Run(peek, 0.0, 4.0);
    CHECK(peek.Offset() == 0.0);
}

TEST_CASE("scroll peek: a dump at a time sees the offset the clock gives") {
    ScrollPeek peek;
    peek.RunTo(2.3);
    CHECK(peek.Offset() < -40.0);
}

TEST_CASE("scroll peek: between its steps nothing moves, and the next step's time is known") {
    ScrollPeek peek;
    CHECK_FALSE(peek.NextStep());
    peek.Start(10.0);
    CHECK(*peek.NextStep() == doctest::Approx(10.08));
    peek.Advance(10.5);
    CHECK_FALSE(peek.Moving());
    CHECK(*peek.NextStep() == doctest::Approx(11.3));
    peek.Advance(11.4);
    CHECK(peek.Moving());
    CHECK(*peek.NextStep() == doctest::Approx(13.5));
    peek.Advance(13.6);
    CHECK(peek.Moving());
    CHECK_FALSE(peek.NextStep());
}

TEST_CASE("scroll peek: a scroll leaves no step to wait for") {
    ScrollPeek peek;
    peek.Start(0.0);
    peek.Advance(0.5);
    peek.Cancel(0.6);
    CHECK_FALSE(peek.NextStep());
    CHECK_FALSE(peek.Moving());
}

TEST_CASE("scroll peek: the frames stop once what is left of the spring cannot be seen, and it stays unseen") {
    ScrollPeek peek;
    peek.Start(0.0);
    double stopped = 0.0;
    for (double t = 3.6; t < 9.0; t += 1.0 / 60.0) {
        peek.Advance(t);
        if (stopped == 0.0 && !peek.Moving()) stopped = t;
        if (stopped > 0.0) CHECK(std::abs(peek.Offset()) < 0.1);
    }
    CHECK(stopped > 5.0);
    CHECK(stopped < 6.5);
}
