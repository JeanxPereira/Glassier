#include <Glassier/Runtime/Spring.h>
#include <Glassier/Window/TrafficLightsController.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace Glassier;
using namespace Glassier::Window;
using Type = Platform::PointerEvent::Type;

namespace {

constexpr double kPi = 3.14159265358979323846;

// Centres of the three 14 x 14 frames at x 9, 32, 55 and y 9 (Notes AppKit\TrafficLights.md).
constexpr Point kClose{16.0, 16.0};
constexpr Point kMinimize{39.0, 16.0};
constexpr Point kZoom{62.0, 16.0};
constexpr Point kGap{27.0, 16.0};       // between close and minimize, inside the group rectangle
constexpr Point kAboveGroup{39.0, 4.0}; // above the three frames
constexpr Point kElsewhere{200.0, 150.0};

Platform::PointerEvent Event(Type type, Point position, int button = 0) {
    return Platform::PointerEvent{type, position, button};
}

// The critically damped closed form from rest to 1, the analytic curve the integrator follows to
// within one step of 1/300 s.
double CriticalIn(double response, double t) {
    const double omega = 2.0 * kPi / response;
    return 1.0 - std::exp(-omega * t) * (1.0 + omega * t);
}

// Runs the controller for `seconds` in steps of `step`, and a spring with it when given.
void Run(TrafficLightsController& c, double seconds, double step = 0.01, Runtime::Spring* ref = nullptr) {
    for (double t = 0.0; t < seconds - 1e-12; t += step) {
        c.Advance(step);
        if (ref != nullptr) ref->Advance(step);
    }
}

} // namespace

TEST_CASE("controller: idle at construction, no frame needed") {
    TrafficLightsController c;
    for (int i = 0; i < 3; ++i) CHECK(c.Visual(i) == TrafficLightVisual{});
    CHECK_FALSE(c.NeedsFrame());
}

TEST_CASE("controller: group hover gives interaction state 2 on all three buttons") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Move, kMinimize));
    for (int i = 0; i < 3; ++i) CHECK(c.Visual(i).interactionState == 2);
    CHECK(c.NeedsFrame());
}

TEST_CASE("controller: the group is the union of the three frames, gaps included") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Move, kGap));
    CHECK(c.Visual(0).interactionState == 2);
    c.OnPointer(Event(Type::Move, kAboveGroup));
    CHECK(c.Visual(0).interactionState == 0);
    c.OnPointer(Event(Type::Move, {8.9, 16.0}));
    CHECK(c.Visual(0).interactionState == 0);
    c.OnPointer(Event(Type::Move, {9.0, 16.0}));
    CHECK(c.Visual(0).interactionState == 2);
    c.OnPointer(Event(Type::Move, {68.9, 16.0}));
    CHECK(c.Visual(2).interactionState == 2);
    c.OnPointer(Event(Type::Move, {69.0, 16.0}));
    CHECK(c.Visual(2).interactionState == 0);
}

TEST_CASE("controller: hovering any one button reveals the glyphs of all three together") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Move, kZoom));
    Runtime::Spring ref({0.1, 1.0}, 0.0);
    ref.SetTarget(1.0);
    for (int step = 0; step < 4; ++step) {
        c.Advance(0.01);
        ref.Advance(0.01);
        for (int i = 0; i < 3; ++i) CHECK(c.Visual(i).glyphOpacity == ref.Value());
    }
}

TEST_CASE("controller: glyph opacity in is the integrator of response 0.1, critically damped") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Move, kClose));
    Runtime::Spring ref({0.1, 1.0}, 0.0);
    ref.SetTarget(1.0);
    double elapsed = 0.0;
    for (int i = 0; i < 5; ++i) {
        c.Advance(0.01);
        ref.Advance(0.01);
        elapsed += 0.01;
        CHECK(c.Visual(0).glyphOpacity == ref.Value());
        // Sanity: within four steps of the analytic curve.
        CHECK(c.Visual(0).glyphOpacity >= CriticalIn(0.1, elapsed - 4.0 / 300.0) - 1e-3);
        CHECK(c.Visual(0).glyphOpacity <= CriticalIn(0.1, elapsed + 1.0 / 300.0) + 1e-3);
    }
    Run(c, 0.5);
    CHECK(c.Visual(0).glyphOpacity == 1.0);
    CHECK_FALSE(c.NeedsFrame());
}

TEST_CASE("controller: glyph opacity out is the same integrator back to 0") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Move, kClose));
    Runtime::Spring ref({0.1, 1.0}, 0.0);
    ref.SetTarget(1.0);
    Run(c, 0.5, 0.01, &ref);
    CHECK(ref.Settled());
    c.OnPointer(Event(Type::Move, kElsewhere));
    ref.SetTarget(0.0);
    CHECK(c.Visual(0).interactionState == 0);
    for (int i = 0; i < 5; ++i) {
        c.Advance(0.01);
        ref.Advance(0.01);
        CHECK(c.Visual(0).glyphOpacity == ref.Value());
    }
    Run(c, 0.5);
    CHECK(c.Visual(0).glyphOpacity == 0.0);
    CHECK_FALSE(c.NeedsFrame());
}

TEST_CASE("controller: the pointer leaving the window ends the group hover") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Move, kClose));
    c.OnPointer(Event(Type::Leave, {}));
    for (int i = 0; i < 3; ++i) CHECK(c.Visual(i).interactionState == 0);
}

TEST_CASE("controller: retargeting mid-flight keeps the value and the velocity") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Move, kClose));
    c.Advance(0.03);
    const double before = c.Visual(0).glyphOpacity;
    CHECK(before > 0.0);
    c.OnPointer(Event(Type::Move, kElsewhere));
    CHECK(c.Visual(0).glyphOpacity == before); // no jump at the retarget
    // The motion carries on from (position, velocity) towards 0, as a spring retargeted there does.
    for (const double t : {0.01, 0.025, 0.06}) {
        TrafficLightsController d;
        d.OnPointer(Event(Type::Move, kClose));
        d.Advance(0.03);
        d.OnPointer(Event(Type::Move, kElsewhere));
        d.Advance(t);
        Runtime::Spring ref({0.1, 1.0}, 0.0);
        ref.SetTarget(1.0);
        ref.Advance(0.03);
        ref.SetTarget(0.0);
        ref.Advance(t);
        CHECK(d.Visual(0).glyphOpacity == ref.Value());
    }
}

TEST_CASE("controller: press gives state 3 on the held button and turns the capsule on at once") {
    TrafficLightsController c;
    CHECK(c.OnPointer(Event(Type::Down, kMinimize)).action == Action::None);
    CHECK(c.Visual(1).interactionState == 3);
    CHECK(c.Visual(1).pressOpacity == 1.0); // no Advance yet: instant
    CHECK(c.Visual(0).interactionState == 2);
    CHECK(c.Visual(2).interactionState == 2);
    CHECK(c.Visual(0).pressOpacity == 0.0);
    CHECK(c.Visual(2).pressOpacity == 0.0);
}

TEST_CASE("controller: the press capsule fades out with the response 0.5 critical spring") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kClose));
    Runtime::Spring ref({0.5, 1.0}, 1.0);
    Run(c, 0.2, 0.01, &ref);
    CHECK(c.Visual(0).pressOpacity == 1.0); // held: stays on
    c.OnPointer(Event(Type::Up, kClose));
    ref.SetTarget(0.0);
    CHECK(c.Visual(0).interactionState == 2); // still over the group
    CHECK(c.Visual(0).pressOpacity == 1.0);   // the fade has not started to move yet
    double elapsed = 0.0;
    for (int i = 0; i < 20; ++i) {
        c.Advance(0.02);
        ref.Advance(0.02);
        elapsed += 0.02;
        CHECK(c.Visual(0).pressOpacity == ref.Value());
        // Sanity: within four steps of the analytic curve.from 1 to 0.
        CHECK(c.Visual(0).pressOpacity <= 1.0 - CriticalIn(0.5, elapsed - 4.0 / 300.0) + 1e-3);
        CHECK(c.Visual(0).pressOpacity >= 1.0 - CriticalIn(0.5, elapsed + 1.0 / 300.0) - 1e-3);
    }
    Run(c, 2.0);
    CHECK(c.Visual(0).pressOpacity == 0.0);
}

TEST_CASE("controller: pressing again during the fade turns the capsule on at once") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kClose));
    c.OnPointer(Event(Type::Up, kClose));
    c.Advance(0.1);
    CHECK(c.Visual(0).pressOpacity < 1.0);
    c.OnPointer(Event(Type::Down, kClose));
    CHECK(c.Visual(0).pressOpacity == 1.0);
}

TEST_CASE("controller: a disabled button has state 1 and never arms") {
    TrafficLightsController c;
    c.SetEnabled(0, false);
    CHECK(c.Visual(0).interactionState == 1);
    CHECK(c.OnPointer(Event(Type::Down, kClose)).action == Action::None);
    CHECK(c.Visual(0).interactionState == 1);
    CHECK(c.Visual(0).pressOpacity == 0.0);
    CHECK(c.OnPointer(Event(Type::Up, kClose)).action == Action::None);
    // The other buttons still work, and the disabled one keeps state 1 under group hover with no glyph.
    CHECK(c.Visual(1).interactionState == 2);
    Run(c, 0.5);
    CHECK(c.Visual(0).glyphOpacity == 0.0);
    CHECK(c.Visual(1).glyphOpacity == 1.0);
    c.OnPointer(Event(Type::Down, kMinimize));
    CHECK(c.OnPointer(Event(Type::Up, kMinimize)).action == Action::Minimize);
}

TEST_CASE("controller: disabling a held button releases it without firing") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kZoom));
    c.SetEnabled(2, false);
    CHECK(c.Visual(2).interactionState == 1);
    CHECK(c.OnPointer(Event(Type::Up, kZoom)).action == Action::None);
}

// Notes/AppKit/TrafficLights.md, read on 2026-12-07: NSControlTrackMouse's handler takes a left release during tracking as the
// end with result 1 before any inside test; whether the pointer is inside is decided by the last drag, never by where the release
// lands. After the pointer has left, tracking has ended and a release never fires.
TEST_CASE("controller: the release fires by the last drag, not by where it lands") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kClose));
    CHECK(c.OnPointer(Event(Type::Up, kElsewhere)).action == Action::Close);
    c.OnPointer(Event(Type::Down, kClose));
    CHECK(c.OnPointer(Event(Type::Up, kMinimize)).action == Action::Close);
    c.OnPointer(Event(Type::Down, kClose));
    c.OnPointer(Event(Type::Move, kElsewhere));
    CHECK(c.OnPointer(Event(Type::Up, kClose)).action == Action::None); // back inside with no drag inside first
}

TEST_CASE("controller: the action fires once, on the release") {
    TrafficLightsController c;
    CHECK(c.OnPointer(Event(Type::Down, kClose)).action == Action::None);
    CHECK(c.OnPointer(Event(Type::Move, {18.0, 12.0})).action == Action::None);
    CHECK(c.OnPointer(Event(Type::Up, {18.0, 12.0})).action == Action::Close);
    CHECK(c.OnPointer(Event(Type::Up, {18.0, 12.0})).action == Action::None);
    CHECK(c.OnPointer(Event(Type::Move, kClose)).action == Action::None);
}

TEST_CASE("controller: the three frames map to close, minimize, zoom") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kMinimize));
    CHECK(c.OnPointer(Event(Type::Up, kMinimize)).action == Action::Minimize);
    c.OnPointer(Event(Type::Down, kZoom));
    CHECK(c.OnPointer(Event(Type::Up, kZoom)).action == Action::ToggleFullScreen);
    c.OnPointer(Event(Type::Down, kClose));
    CHECK(c.OnPointer(Event(Type::Up, kClose)).action == Action::Close);
}

TEST_CASE("controller: the zoom button toggles full screen, with Option it zooms; Option minimizes all") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kZoom));
    CHECK(c.OnPointer(Event(Type::Up, kZoom)).action == Action::ToggleFullScreen);
    c.OnModifiers(true);
    c.OnPointer(Event(Type::Down, kZoom));
    CHECK(c.OnPointer(Event(Type::Up, kZoom)).action == Action::Zoom);
    c.OnPointer(Event(Type::Down, kMinimize));
    CHECK(c.OnPointer(Event(Type::Up, kMinimize)).action == Action::MinimizeAll);
    c.OnPointer(Event(Type::Down, kClose));
    CHECK(c.OnPointer(Event(Type::Up, kClose)).action == Action::Close); // no Option variant is read for close
    CHECK(c.OptionDown());
}

TEST_CASE("controller: the third button is full-screen enter, expand with Option during group hover") {
    TrafficLightsController c;
    CHECK(c.Zoom() == ZoomVariant::FullScreenEnter);
    c.OnModifiers(true);
    CHECK(c.Zoom() == ZoomVariant::FullScreenEnter); // not over the group: the flags monitor is not running
    c.OnPointer(Event(Type::Move, kClose));
    CHECK(c.Zoom() == ZoomVariant::Expand);
    c.OnModifiers(false);
    CHECK(c.Zoom() == ZoomVariant::FullScreenEnter);
    c.OnModifiers(true);
    c.OnPointer(Event(Type::Move, kElsewhere));
    CHECK(c.Zoom() == ZoomVariant::FullScreenEnter);
}

TEST_CASE("controller: leaving the frame while held un-highlights, coming back highlights again and still fires") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kClose));
    CHECK(c.Visual(0).interactionState == 3);
    c.OnPointer(Event(Type::Move, kElsewhere));
    CHECK(c.Visual(0).interactionState == 0);
    c.OnPointer(Event(Type::Move, kClose));
    CHECK(c.Visual(0).interactionState == 3);
    CHECK(c.OnPointer(Event(Type::Up, kClose)).action == Action::Close);
}

TEST_CASE("controller: releasing outside the held frame never fires") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kClose));
    c.OnPointer(Event(Type::Move, kElsewhere));
    const Fired fired = c.OnPointer(Event(Type::Up, kElsewhere));
    CHECK(fired.action == Action::None);
    CHECK(fired.consumed);
    CHECK(c.OnPointer(Event(Type::Up, kClose)).action == Action::None); // the hold ended with the release
}

TEST_CASE("controller: group hover is independent of tracking") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kClose));
    c.OnPointer(Event(Type::Move, kGap)); // out of the held frame, still inside the group
    CHECK(c.Visual(0).interactionState == 2);
    CHECK(c.Visual(1).interactionState == 2);
    c.OnPointer(Event(Type::Move, kAboveGroup)); // out of the group with the button held
    for (int i = 0; i < 3; ++i) CHECK(c.Visual(i).interactionState == 0);
    c.OnPointer(Event(Type::Move, kClose));
    CHECK(c.Visual(0).interactionState == 3);
    CHECK(c.Visual(1).interactionState == 2);
}

TEST_CASE("controller: a click on a disabled button is not consumed, one on an enabled button is") {
    TrafficLightsController c;
    c.SetEnabled(1, false);
    CHECK_FALSE(c.OnPointer(Event(Type::Down, kMinimize)).consumed);
    CHECK_FALSE(c.OnPointer(Event(Type::Up, kMinimize)).consumed);
    CHECK(c.OnPointer(Event(Type::Down, kClose)).consumed);
    CHECK(c.OnPointer(Event(Type::Up, kClose)).consumed);
    CHECK_FALSE(c.OnPointer(Event(Type::Down, kElsewhere)).consumed);
}

TEST_CASE("controller: hover reveals the glyphs of an inactive window too") {
    TrafficLightsController c;
    c.OnWindowActive(false);
    c.OnPointer(Event(Type::Move, kZoom));
    Run(c, 0.5);
    for (int i = 0; i < 3; ++i) {
        CHECK(c.Visual(i).interactionState == 2);
        CHECK(c.Visual(i).glyphOpacity == 1.0);
    }
}

TEST_CASE("controller: cancel between press and release ends the hold, Leave only un-highlights") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kClose));
    c.OnPointer(Event(Type::Cancel, {}));
    CHECK(c.Visual(0).interactionState != 3);
    CHECK(c.OnPointer(Event(Type::Up, kClose)).action == Action::None);
    c.OnPointer(Event(Type::Down, kClose));
    c.OnPointer(Event(Type::Leave, {}));
    CHECK(c.Visual(0).interactionState == 0);
    CHECK(c.OnPointer(Event(Type::Up, kElsewhere)).action == Action::None);
}
TEST_CASE("controller: a press that starts outside the frames arms nothing") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kElsewhere));
    CHECK(c.OnPointer(Event(Type::Up, kClose)).action == Action::None);
}

TEST_CASE("controller: only the left button arms and fires") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kClose, 1));
    CHECK(c.Visual(0).interactionState != 3);
    CHECK(c.OnPointer(Event(Type::Up, kClose, 1)).action == Action::None);
    c.OnPointer(Event(Type::Down, kClose, 0));
    CHECK(c.OnPointer(Event(Type::Up, kClose, 1)).action == Action::None); // a right release does not disturb the held press
    CHECK(c.OnPointer(Event(Type::Up, kClose, 0)).action == Action::Close);
}

TEST_CASE("controller: the frame edges are 14 x 14, half open") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, {9.0, 9.0}));
    CHECK(c.OnPointer(Event(Type::Up, {22.9, 22.9})).action == Action::Close);
    c.OnPointer(Event(Type::Down, {23.0, 16.0}));
    CHECK(c.OnPointer(Event(Type::Up, {23.0, 16.0})).action == Action::None);
    c.OnPointer(Event(Type::Down, {8.9, 16.0}));
    CHECK(c.OnPointer(Event(Type::Up, {8.9, 16.0})).action == Action::None);
}

TEST_CASE("controller: no group hover during a live resize") {
    TrafficLightsController c;
    c.OnLiveResize(true);
    c.OnPointer(Event(Type::Move, kClose));
    CHECK(c.Visual(0).interactionState == 0);
    c.OnLiveResize(false);
    c.OnPointer(Event(Type::Move, kClose));
    CHECK(c.Visual(0).interactionState == 2);
    c.OnLiveResize(true);
    CHECK(c.Visual(0).interactionState == 0);
}

TEST_CASE("controller: an edited document shows the close glyph while idle, the others stay hidden") {
    TrafficLightsController c;
    c.SetEdited(true);
    CHECK(c.NeedsFrame());
    Run(c, 0.5);
    CHECK(c.Visual(0).glyphOpacity == 1.0);
    CHECK(c.Visual(0).interactionState == 0);
    CHECK(c.Visual(1).glyphOpacity == 0.0);
    CHECK(c.Visual(2).glyphOpacity == 0.0);
    c.SetEdited(false);
    Run(c, 0.5);
    CHECK(c.Visual(0).glyphOpacity == 0.0);
}

TEST_CASE("controller: an edited window created settled has its close glyph at 1 at once, no fade-in") {
    TrafficLightsController c;
    c.SetEdited(true, false);
    CHECK(c.Visual(0).glyphOpacity == 1.0);
    CHECK(c.Visual(1).glyphOpacity == 0.0);
    CHECK(c.Visual(2).glyphOpacity == 0.0);
    CHECK_FALSE(c.NeedsFrame());
    c.Advance(0.1);
    CHECK(c.Visual(0).glyphOpacity == 1.0);
}

TEST_CASE("controller: the window's active state is kept and does not change the interaction state") {
    TrafficLightsController c;
    c.OnWindowActive(false);
    CHECK_FALSE(c.WindowActive());
    c.OnPointer(Event(Type::Move, kClose));
    CHECK(c.Visual(0).interactionState == 2); // hover works in an inactive window
    c.OnWindowActive(true);
    CHECK(c.WindowActive());
}

TEST_CASE("controller: NeedsFrame follows the springs") {
    TrafficLightsController c;
    CHECK_FALSE(c.NeedsFrame());
    c.OnPointer(Event(Type::Move, kClose));
    CHECK(c.NeedsFrame());
    Run(c, 1.0);
    CHECK_FALSE(c.NeedsFrame());
    c.OnPointer(Event(Type::Down, kClose));
    c.OnPointer(Event(Type::Up, kClose));
    CHECK(c.NeedsFrame()); // the press capsule is fading
    Run(c, 3.0);
    CHECK(c.NeedsFrame() == false);
}

// Notes/AppKit/TrafficLights.md, read on 2026-12-07: the flex recognizer sees the mouse down (the window sends it to the gesture
// recognizers before the button's mouseDown:), but the button's tracking loop takes every drag and the release from the queue
// without sending them, so the long press never sees the pointer move: a mouse press lifts and never stretches, and ends at the
// release (a cancel when the tracking loop returns), wherever the pointer went.
bool SameTransform(const TrafficLightTransform& a, const TrafficLightTransform& b) {
    const auto near = [](double x, double y) { return std::abs(x - y) < 1e-6; };
    return near(a.scaleX, b.scaleX) && near(a.scaleY, b.scaleY) && near(a.translateX, b.translateX) && near(a.translateY, b.translateY);
}

TEST_CASE("controller: a mouse press lifts the button and moves never stretch it") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kClose));
    for (int frame = 0; frame < 120; ++frame) c.Advance(1.0 / 60.0);
    const TrafficLightTransform held = c.Visual(0).transform;
    CHECK(held.scaleX > 1.0);
    c.OnPointer(Event(Type::Move, {kClose.x + 5.0, kClose.y + 3.0}));
    for (int frame = 0; frame < 120; ++frame) c.Advance(1.0 / 60.0);
    CHECK(SameTransform(c.Visual(0).transform, held));
    c.OnPointer(Event(Type::Move, kElsewhere));
    for (int frame = 0; frame < 120; ++frame) c.Advance(1.0 / 60.0);
    CHECK(SameTransform(c.Visual(0).transform, held)); // the hold, and with it the lift, outlives leaving the frame
    c.OnPointer(Event(Type::Up, kElsewhere));
    for (int frame = 0; frame < 300; ++frame) c.Advance(1.0 / 60.0);
    CHECK(SameTransform(c.Visual(0).transform, {}));
}

// TrafficLights.md "Enabled and disabled" and FullScreen.md: in full screen the third button is widget type 5, fullscreen(.exit),
// whatever Option (the tile fills the screen); minimize is disabled; close stays enabled. Type 5's action is toggleFullScreen:.
TEST_CASE("controller: in full screen the third button exits full screen and minimize is disabled") {
    TrafficLightsController c;
    c.OnFullScreen(true);
    CHECK(c.Zoom() == ZoomVariant::FullScreenExit);
    c.OnModifiers(true);
    c.OnPointer(Event(Type::Move, kZoom));
    CHECK(c.Zoom() == ZoomVariant::FullScreenExit);
    c.OnPointer(Event(Type::Down, kZoom));
    CHECK(c.OnPointer(Event(Type::Up, kZoom)).action == Action::ToggleFullScreen);
    CHECK(c.Visual(1).interactionState == 1);
    CHECK(c.Visual(0).interactionState != 1);
    c.OnModifiers(false);
    c.OnFullScreen(false);
    CHECK(c.Visual(1).interactionState != 1);
    CHECK(c.Zoom() == ZoomVariant::FullScreenEnter);
}
