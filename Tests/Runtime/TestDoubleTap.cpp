#include "Runtime/DoubleTap.h"

#include <doctest/doctest.h>

using Glassier::Runtime::DoubleTap;

namespace {

constexpr int kLeft = 0, kRight = 2;

bool Tap(DoubleTap& taps, int key, double time, double held = 0.08) {
    const bool twice = taps.Down(key, time);
    taps.Up(key, time + held);
    return twice;
}

} // namespace

TEST_CASE("DoubleTap: the second press of the same key within the interval asks; a third begins again") {
    DoubleTap taps;
    CHECK_FALSE(Tap(taps, kLeft, 1.0));
    CHECK(taps.Down(kLeft, 1.3));
    CHECK_FALSE(taps.Down(kLeft, 1.35));   // the keyboard's repeat
    taps.Up(kLeft, 1.4);
    CHECK_FALSE(Tap(taps, kLeft, 1.6));
    CHECK(Tap(taps, kLeft, 1.9));
}

TEST_CASE("DoubleTap: too late, the other key or anything between is no double tap") {
    DoubleTap taps;
    CHECK_FALSE(Tap(taps, kLeft, 1.0));
    CHECK_FALSE(Tap(taps, kLeft, 1.6));   // late, but the first of the next two
    CHECK(Tap(taps, kLeft, 2.0));
    CHECK_FALSE(Tap(taps, kLeft, 3.0));
    CHECK_FALSE(Tap(taps, kRight, 3.2));
    // Control+C twice.
    for (const double time : {5.0, 5.2}) {
        CHECK_FALSE(taps.Down(kLeft, time));
        taps.Other(), taps.Up(kLeft, time + 0.1);
    }
    // A click between the two.
    CHECK_FALSE(Tap(taps, kLeft, 7.0));
    taps.Other();
    CHECK_FALSE(Tap(taps, kLeft, 7.2));
    // Both keys held together.
    CHECK_FALSE(taps.Down(kLeft, 9.0));
    CHECK_FALSE(taps.Down(kRight, 9.1));
    taps.Up(kLeft, 9.15), taps.Up(kRight, 9.2);
    CHECK_FALSE(Tap(taps, kRight, 9.3));
}

TEST_CASE("DoubleTap: the first release is between a tenth and nine tenths of the way, and a second press that fails is no first") {
    DoubleTap taps;
    CHECK_FALSE(Tap(taps, kLeft, 1.0, 0.02));   // let go too soon for a second 0.4 s after
    CHECK_FALSE(Tap(taps, kLeft, 1.4));
    CHECK_FALSE(Tap(taps, kLeft, 1.7));         // the failed one began nothing: this is a first
    CHECK(Tap(taps, kLeft, 2.0));
    CHECK_FALSE(Tap(taps, kLeft, 3.0, 0.38));   // held nearly until the second
    CHECK_FALSE(Tap(taps, kLeft, 3.4));
    CHECK_FALSE(Tap(taps, kLeft, 5.0, 0.7));    // held past the interval
    CHECK_FALSE(Tap(taps, kLeft, 5.8));
    CHECK(Tap(taps, kLeft, 6.0));
}

TEST_CASE("DoubleTap: it is on its way from the key's press to the end of the interval") {
    DoubleTap taps;
    CHECK_FALSE(taps.Pending(0.0));
    CHECK_FALSE(Tap(taps, kLeft, 1.0));
    CHECK(taps.Pending(1.4));
    CHECK_FALSE(taps.Pending(1.6));
    CHECK_FALSE(Tap(taps, kLeft, 2.0));
    CHECK(taps.Down(kLeft, 2.2));
    CHECK_FALSE(taps.Pending(2.2));
}
