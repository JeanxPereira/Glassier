#include <Glassier/Window/Zoom.h>

#include <doctest/doctest.h>

#include <cmath>

using namespace Glassier;
using Window::ZoomController;
using Window::ZoomStep;

namespace {

void CheckRect(const Rect& actual, double x, double y, double width, double height) {
    CHECK(actual.x == doctest::Approx(x));
    CHECK(actual.y == doctest::Approx(y));
    CHECK(actual.width == doctest::Approx(width));
    CHECK(actual.height == doctest::Approx(height));
}

const Rect kWork{0, 0, 1920, 1032};
const Rect kWindow{720, 366, 480, 300};

} // namespace

TEST_CASE("The duration is ln(d / 100 + 1) * 181 / 750 capped at 0.35") {
    const double scale = 181.0 / 750.0;
    // d = 50, 100, 200, 300 are under the cap.
    CHECK(Window::ZoomAnimationDuration({0, 0, 100, 100}, {50, 0, 100, 100}) == doctest::Approx(std::log(1.5) * scale));
    CHECK(Window::ZoomAnimationDuration({0, 0, 100, 100}, {0, 0, 200, 100}) == doctest::Approx(std::log(2.0) * scale));
    CHECK(Window::ZoomAnimationDuration({0, 0, 100, 100}, {0, 200, 100, 100}) == doctest::Approx(std::log(3.0) * scale));
    CHECK(Window::ZoomAnimationDuration({0, 0, 100, 100}, {0, 0, 100, 400}) == doctest::Approx(std::log(4.0) * scale));
    // The largest of the four deltas decides, in absolute value.
    CHECK(Window::ZoomAnimationDuration({100, 100, 400, 400}, {0, 90, 400, 390}) == doctest::Approx(std::log(2.0) * scale));
    // 330 is the first distance past the cap, and the work area from the demo window is far past it.
    CHECK(Window::ZoomAnimationDuration({0, 0, 100, 100}, {0, 0, 100, 430}) == 0.35);
    CHECK(Window::ZoomAnimationDuration(kWindow, kWork) == 0.35);
    CHECK(Window::ZoomAnimationDuration(kWork, kWindow) == 0.35);
    // No change, no animation.
    CHECK(Window::ZoomAnimationDuration(kWindow, kWindow) == 0.0);
}

TEST_CASE("The eased value is sin(t * pi / 2) squared, clamped") {
    CHECK(Window::ZoomEase(0.0) == 0.0);
    CHECK(Window::ZoomEase(0.5) == doctest::Approx(0.5));
    CHECK(Window::ZoomEase(1.0) == doctest::Approx(1.0));
    CHECK(Window::ZoomEase(0.25) == doctest::Approx(std::pow(std::sin(3.14159265358979323846 / 8.0), 2.0)));
    CHECK(Window::ZoomEase(-1.0) == 0.0);
    CHECK(Window::ZoomEase(2.0) == doctest::Approx(1.0));
}

TEST_CASE("A near edge rounds within 0.125 of a whole number after the 0.01 bias, else floors") {
    CHECK(Window::ZoomSnapNearEdge(10.0) == 10.0);
    CHECK(Window::ZoomSnapNearEdge(9.99) == 10.0);
    CHECK(Window::ZoomSnapNearEdge(10.5) == 10.0);
    CHECK(Window::ZoomSnapNearEdge(10.87) == 11.0); // 10.88 is 0.12 from 11
    CHECK(Window::ZoomSnapNearEdge(10.86) == 10.0); // 10.87 is 0.13 from 11
    CHECK(Window::ZoomSnapNearEdge(-3.5) == -4.0);
}

TEST_CASE("A far edge rounds within 0.125 of a whole number after the 0.01 bias, else ceils") {
    CHECK(Window::ZoomSnapFarEdge(10.0) == 10.0);
    CHECK(Window::ZoomSnapFarEdge(10.01) == 10.0);
    CHECK(Window::ZoomSnapFarEdge(10.5) == 11.0);
    CHECK(Window::ZoomSnapFarEdge(10.13) == 10.0); // 10.12 is 0.12 from 10
    CHECK(Window::ZoomSnapFarEdge(10.14) == 11.0); // 10.13 is 0.13 from 10
}

TEST_CASE("The frame at an eased value interpolates origin and far edge and snaps them") {
    const Rect from{0, 0, 100, 100};
    const Rect to{100, 50, 500, 300};
    CheckRect(Window::ZoomFrameAt(from, to, 0.0), 0, 0, 100, 100);
    CheckRect(Window::ZoomFrameAt(from, to, 1.0), 100, 50, 500, 300);
    // Origin (50, 25), far edge (350, 225).
    CheckRect(Window::ZoomFrameAt(from, to, 0.5), 50, 25, 300, 200);
    // A fractional origin floors and a fractional far edge ceils: 0.3 gives origin 30.0 and 15.0, far edge 100 + 500 * 0.3 = 250 and 100 + 250 * 0.3 = 175.
    CheckRect(Window::ZoomFrameAt(from, to, 0.3), 30, 15, 220, 160);
    // 0.333 gives origin 33.3 and 16.65, floored to 33 and 16, far edge 266.5 and 183.25, ceiled to 267 and 184.
    CheckRect(Window::ZoomFrameAt(from, to, 0.333), 33, 16, 234, 168);
}

TEST_CASE("A frame is zoomed within 10 of the standard frame on every field") {
    CHECK(Window::ZoomIsZoomed(kWork, kWork));
    CHECK(Window::ZoomIsZoomed({10, -10, 1930, 1022}, kWork));
    CHECK_FALSE(Window::ZoomIsZoomed({11, 0, 1920, 1032}, kWork));
    CHECK_FALSE(Window::ZoomIsZoomed({0, 0, 1920, 1000}, kWork));
    CHECK_FALSE(Window::ZoomIsZoomed(kWindow, kWork));
}

TEST_CASE("The frame to go back to is the saved one, or the standard frame 20 smaller when that is empty or the standard size") {
    CheckRect(Window::ZoomOutFrame(kWindow, kWork), 720, 366, 480, 300);
    CheckRect(Window::ZoomOutFrame({}, kWork), 0, 0, 1900, 1012);
    CheckRect(Window::ZoomOutFrame({5, 5, 1920, 1032}, kWork), 0, 0, 1900, 1012);
}

TEST_CASE("A zoom in runs the eased frames and enters the maximized state with its last frame") {
    ZoomController zoom;
    const ZoomStep first = zoom.Begin(kWindow, kWork, false, kWindow, true, 10.0);
    CHECK(zoom.CurrentPhase() == ZoomController::Phase::In);
    CHECK_FALSE(first.finished);
    CHECK_FALSE(first.enterMaximized);
    CHECK_FALSE(first.leaveMaximized);
    CHECK(first.shadowVisible);
    CheckRect(first.frame, 720, 366, 480, 300);
    CheckRect(zoom.SavedFrame(), 720, 366, 480, 300);

    const ZoomStep half = *zoom.Step(10.0 + 0.175);
    const Rect expected = Window::ZoomFrameAt(kWindow, kWork, 0.5);
    CheckRect(half.frame, expected.x, expected.y, expected.width, expected.height);
    CHECK(half.shadowVisible);
    CHECK_FALSE(half.enterMaximized);
    CHECK(zoom.Active());

    const ZoomStep last = *zoom.Step(10.0 + 0.36);
    CHECK(last.finished);
    CHECK(last.enterMaximized);
    CHECK_FALSE(last.shadowVisible);
    CheckRect(last.frame, 0, 0, 1920, 1032);
    CHECK_FALSE(zoom.Active());
    CHECK_FALSE(zoom.Step(11.0).has_value());
}

TEST_CASE("A zoom out leaves the maximized state with its first frame, which shows the shadow again") {
    ZoomController zoom;
    const ZoomStep first = zoom.Begin(kWork, kWork, true, kWindow, true, 2.0);
    CHECK(zoom.CurrentPhase() == ZoomController::Phase::Out);
    CHECK(first.leaveMaximized);
    CHECK(first.shadowVisible);
    CHECK_FALSE(first.enterMaximized);
    CHECK_FALSE(first.finished);
    CheckRect(first.frame, 0, 0, 1920, 1032);
    const ZoomStep middle = *zoom.Step(2.1);
    CHECK_FALSE(middle.leaveMaximized);
    CHECK(middle.shadowVisible);
    const ZoomStep last = *zoom.Step(2.4);
    CHECK(last.finished);
    CHECK(last.shadowVisible);
    CHECK_FALSE(last.enterMaximized);
    CheckRect(last.frame, 720, 366, 480, 300);
}

TEST_CASE("Without animation a zoom is one step") {
    ZoomController in;
    const ZoomStep entered = in.Begin(kWindow, kWork, false, kWindow, false, 0.0);
    CHECK(entered.finished);
    CHECK(entered.enterMaximized);
    CHECK_FALSE(entered.shadowVisible);
    CheckRect(entered.frame, 0, 0, 1920, 1032);
    CHECK_FALSE(in.Active());

    ZoomController out;
    const ZoomStep left = out.Begin(kWork, kWork, true, kWindow, false, 0.0);
    CHECK(left.finished);
    CHECK(left.leaveMaximized);
    CHECK_FALSE(left.enterMaximized);
    CHECK(left.shadowVisible);
    CheckRect(left.frame, 720, 366, 480, 300);
    CHECK_FALSE(out.Active());
}

TEST_CASE("A window that is not maximized but sits on the standard frame zooms out to the saved frame") {
    ZoomController zoom;
    const ZoomStep step = zoom.Begin({3, 4, 1925, 1030}, kWork, false, kWindow, false, 0.0);
    CHECK(step.finished);
    CHECK_FALSE(step.leaveMaximized);
    CheckRect(step.frame, 720, 366, 480, 300);
}

TEST_CASE("A click while a zoom in runs reverses it from the frame reached, back to the saved frame") {
    ZoomController zoom;
    zoom.Begin(kWindow, kWork, false, kWindow, true, 0.0);
    const ZoomStep reached = *zoom.Step(0.1);
    const ZoomStep reversed = zoom.Begin(reached.frame, kWork, false, kWindow, true, 0.1);
    CHECK(zoom.CurrentPhase() == ZoomController::Phase::Out);
    CHECK_FALSE(reversed.leaveMaximized);
    CHECK(reversed.shadowVisible);
    CheckRect(reversed.frame, reached.frame.x, reached.frame.y, reached.frame.width, reached.frame.height);
    CheckRect(zoom.SavedFrame(), 720, 366, 480, 300);
    const ZoomStep last = *zoom.Step(0.1 + 0.36);
    CHECK(last.finished);
    CHECK_FALSE(last.enterMaximized);
    CHECK(last.shadowVisible);
    CheckRect(last.frame, 720, 366, 480, 300);
}

TEST_CASE("A click while a zoom out runs reverses it from the frame reached, on to the standard frame") {
    ZoomController zoom;
    zoom.Begin(kWork, kWork, true, kWindow, true, 0.0);
    const ZoomStep reached = *zoom.Step(0.1);
    zoom.Begin(reached.frame, kWork, false, kWindow, true, 0.1);
    CHECK(zoom.CurrentPhase() == ZoomController::Phase::In);
    const ZoomStep last = *zoom.Step(0.1 + 0.36);
    CHECK(last.finished);
    CHECK(last.enterMaximized);
    CHECK_FALSE(last.shadowVisible);
    CheckRect(last.frame, 0, 0, 1920, 1032);
}

TEST_CASE("Cancel ends the zoom where it is") {
    ZoomController zoom;
    zoom.Begin(kWindow, kWork, false, kWindow, true, 0.0);
    zoom.Step(0.1);
    zoom.Cancel();
    CHECK_FALSE(zoom.Active());
    CHECK_FALSE(zoom.Step(0.2).has_value());
}

TEST_CASE("The shadow is hidden only from the last frame of a zoom in to the first frame of a zoom out") {
    // The visibility over a whole in and out, frame by frame at 60 Hz.
    ZoomController zoom;
    bool hiddenSeen = false;
    ZoomStep step = zoom.Begin(kWindow, kWork, false, kWindow, true, 0.0);
    CHECK(step.shadowVisible);
    double now = 0.0;
    while (zoom.Active()) {
        now += 1.0 / 60.0;
        step = *zoom.Step(now);
        if (!step.shadowVisible) {
            CHECK(step.finished);
            hiddenSeen = true;
        }
    }
    CHECK(hiddenSeen);
    step = zoom.Begin(kWork, kWork, true, kWindow, true, now);
    CHECK(step.shadowVisible);
    while (zoom.Active()) {
        now += 1.0 / 60.0;
        step = *zoom.Step(now);
        CHECK(step.shadowVisible);
    }
}
