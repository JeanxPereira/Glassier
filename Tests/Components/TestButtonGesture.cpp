// SwiftUI's button gesture (26B131): PrimitiveButtonGestureCore's location classes, PrimitiveButtonGestureCallbacks.dispatch's
// press phases and when the action runs, as Notes\SwiftUICore\ButtonGesture26B131.md reads them; and ButtonTracker driving them.

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ButtonGesture.h>

#include <doctest/doctest.h>

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Components;

// CGRectContainsPoint run by `re judge` (Tools\Glass\ButtonGestureCases.py writes GlassierReferences\CoreGraphics\ButtonGesture,
// gitignored; without it this prints NOT VERIFIED and fails). With no outset the location is inside the bounds exactly when
// CGRectContainsPoint says so, and beyond otherwise.
TEST_CASE("ButtonGesture: the location test against CGRectContainsPoint, case by case") {
    const auto file = AppleResource("CoreGraphics/ButtonGesture/RectContainsPoint.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/CoreGraphics/ButtonGesture/RectContainsPoint.txt is absent\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        Size size;
        Point point;
        int result = 0;
        fields >> size.width >> size.height >> point.x >> point.y >> result;
        INFO(line);
        CHECK((ButtonClassifyLocation(point, size, 0.0) == ButtonLocationClass::Inside) == (result != 0));
        ++cases;
    }
    CHECK(cases > 0);
}

TEST_CASE("ButtonGesture: the outset by the event's kind on the Mac idiom") {
    CHECK(ButtonOutset(ButtonPointerKind::Touch) == 16.0);
    CHECK(ButtonOutset(ButtonPointerKind::Mouse) == 0.0);
    // The environment's buttonOutset, when set, replaces the idiom's.
    CHECK(ButtonOutset(ButtonPointerKind::Mouse, 7.0) == 7.0);
    CHECK(ButtonOutset(ButtonPointerKind::Touch, 7.0) == 7.0);
}

TEST_CASE("ButtonGesture: a location is inside the bounds, within the outset, or beyond (CGRectContainsPoint, CGRectInset)") {
    const Size size{52.0, 24.0};
    CHECK(ButtonClassifyLocation({0.0, 0.0}, size, 0.0) == ButtonLocationClass::Inside);       // the minimum edges are inside
    CHECK(ButtonClassifyLocation({51.9, 23.9}, size, 0.0) == ButtonLocationClass::Inside);
    CHECK(ButtonClassifyLocation({52.0, 12.0}, size, 0.0) == ButtonLocationClass::Beyond);     // the maximum edges are not
    CHECK(ButtonClassifyLocation({26.0, 24.0}, size, 0.0) == ButtonLocationClass::Beyond);
    CHECK(ButtonClassifyLocation({-0.1, 12.0}, size, 0.0) == ButtonLocationClass::Beyond);
    CHECK(ButtonClassifyLocation({-10.0, 12.0}, size, 16.0) == ButtonLocationClass::Outset);
    CHECK(ButtonClassifyLocation({60.0, 30.0}, size, 16.0) == ButtonLocationClass::Outset);
    CHECK(ButtonClassifyLocation({-16.0, 12.0}, size, 16.0) == ButtonLocationClass::Outset);
    CHECK(ButtonClassifyLocation({68.0, 12.0}, size, 16.0) == ButtonLocationClass::Beyond);
    CHECK(ButtonClassifyLocation({-16.1, 12.0}, size, 16.0) == ButtonLocationClass::Beyond);
}

TEST_CASE("ButtonGesture: pressPhase maps the location class and the end") {
    CHECK(ButtonPressPhaseOf(ButtonLocationClass::Inside, false) == ButtonPressPhase::Inside);
    CHECK(ButtonPressPhaseOf(ButtonLocationClass::Inside, true) == ButtonPressPhase::Ended);
    CHECK(ButtonPressPhaseOf(ButtonLocationClass::Outset, false) == ButtonPressPhase::Inside);
    CHECK(ButtonPressPhaseOf(ButtonLocationClass::Outset, true) == ButtonPressPhase::Inside);
    CHECK(ButtonPressPhaseOf(ButtonLocationClass::Beyond, false) == ButtonPressPhase::Beyond);
}

TEST_CASE("ButtonGesture: a press dragged out and back in, released inside: pressing follows, the action runs once at the end") {
    const Size size{52.0, 24.0};
    ButtonGesture gesture;
    ButtonGestureOutput out = gesture.Active({26.0, 12.0}, size, ButtonPointerKind::Mouse);
    REQUIRE(out.pressing.has_value());
    CHECK(*out.pressing == ButtonPressPhase::Inside);
    CHECK_FALSE(out.action);
    CHECK(gesture.Pressed());

    out = gesture.Active({26.0, 12.0}, size, ButtonPointerKind::Mouse); // no change of phase: nothing
    CHECK_FALSE(out.pressing.has_value());

    out = gesture.Active({90.0, 12.0}, size, ButtonPointerKind::Mouse);
    REQUIRE(out.pressing.has_value());
    CHECK(*out.pressing == ButtonPressPhase::Beyond);
    CHECK_FALSE(gesture.Pressed());
    CHECK_FALSE(out.action);

    out = gesture.Active({1.0, 1.0}, size, ButtonPointerKind::Mouse); // back in, at the bounds' corner
    REQUIRE(out.pressing.has_value());
    CHECK(*out.pressing == ButtonPressPhase::Inside);

    out = gesture.End({40.0, 12.0}, size, ButtonPointerKind::Mouse);
    REQUIRE(out.pressing.has_value());
    CHECK(*out.pressing == ButtonPressPhase::Idle); // pressing(false) comes first
    CHECK(out.action);
    CHECK_FALSE(gesture.Pressed());
}

TEST_CASE("ButtonGesture: released beyond the outset the gesture fails: the highlight ends, the action does not run") {
    const Size size{52.0, 24.0};
    ButtonGesture gesture;
    gesture.Active({26.0, 12.0}, size, ButtonPointerKind::Mouse);
    const ButtonGestureOutput out = gesture.End({90.0, 12.0}, size, ButtonPointerKind::Mouse);
    CHECK_FALSE(out.action);
    REQUIRE(out.pressing.has_value());
    CHECK(*out.pressing == ButtonPressPhase::Idle);
    CHECK_FALSE(gesture.Pressed());
}

TEST_CASE("ButtonGesture: released after being dragged out: the pressing callback already ended, only the state resets") {
    const Size size{52.0, 24.0};
    ButtonGesture gesture;
    gesture.Active({26.0, 12.0}, size, ButtonPointerKind::Mouse);
    gesture.Active({90.0, 12.0}, size, ButtonPointerKind::Mouse);
    const ButtonGestureOutput out = gesture.End({90.0, 12.0}, size, ButtonPointerKind::Mouse);
    CHECK_FALSE(out.action);
    CHECK_FALSE(out.pressing.has_value());
}

TEST_CASE("ButtonGesture: a touch released within the outset ring runs the action; a mouse there does not") {
    const Size size{52.0, 24.0};
    ButtonGesture touch;
    touch.Active({26.0, 12.0}, size, ButtonPointerKind::Touch);
    const ButtonGestureOutput touched = touch.End({60.0, 12.0}, size, ButtonPointerKind::Touch);
    CHECK(touched.action);

    ButtonGesture mouse;
    mouse.Active({26.0, 12.0}, size, ButtonPointerKind::Mouse);
    CHECK_FALSE(mouse.End({60.0, 12.0}, size, ButtonPointerKind::Mouse).action);
}

TEST_CASE("ButtonGesture: cancel ends a press inside with pressing(false) and never runs the action") {
    const Size size{52.0, 24.0};
    ButtonGesture gesture;
    gesture.Active({26.0, 12.0}, size, ButtonPointerKind::Mouse);
    const ButtonGestureOutput out = gesture.Cancel();
    CHECK_FALSE(out.action);
    REQUIRE(out.pressing.has_value());
    CHECK(*out.pressing == ButtonPressPhase::Idle);
    CHECK_FALSE(gesture.Pressed());
    // Cancelled while dragged out: the callback had ended already.
    gesture.Active({26.0, 12.0}, size, ButtonPointerKind::Mouse);
    gesture.Active({90.0, 12.0}, size, ButtonPointerKind::Mouse);
    CHECK_FALSE(gesture.Cancel().pressing.has_value());
}

TEST_CASE("ButtonTracker: the press begins on the border shape but follows the bounds rectangle while dragged") {
    const Size size{52.0, 24.0};
    ButtonTracker tracker;
    // (1, 1) is in the bounds but outside the capsule's corner: a press there does not begin.
    tracker.Handle(ButtonTracker::Event::Down, {1.0, 1.0}, BorderShape::Capsule, size);
    CHECK(tracker.State() == InteractionState::Idle);
    CHECK_FALSE(tracker.Handle(ButtonTracker::Event::Up, {26.0, 12.0}, BorderShape::Capsule, size));

    tracker.Handle(ButtonTracker::Event::Down, {26.0, 12.0}, BorderShape::Capsule, size);
    CHECK(tracker.State() == InteractionState::Pressed);
    // Dragged to the bounds' corner, outside the capsule's curve but inside the rectangle: still pressed.
    tracker.Handle(ButtonTracker::Event::Move, {1.0, 1.0}, BorderShape::Capsule, size);
    CHECK(tracker.State() == InteractionState::Pressed);
    // Beyond the rectangle: not pressed, not hovering.
    tracker.Handle(ButtonTracker::Event::Move, {90.0, 12.0}, BorderShape::Capsule, size);
    CHECK(tracker.State() == InteractionState::Idle);
    // Back inside the rectangle, released there (outside the curve): the action runs.
    tracker.Handle(ButtonTracker::Event::Move, {1.0, 1.0}, BorderShape::Capsule, size);
    CHECK(tracker.State() == InteractionState::Pressed);
    CHECK(tracker.Handle(ButtonTracker::Event::Up, {1.0, 1.0}, BorderShape::Capsule, size));
    CHECK(tracker.State() == InteractionState::Idle); // the pointer is outside the capsule's curve: no hover
}

TEST_CASE("ButtonTracker: released outside the action does not run; a leave cancels the press") {
    const Size size{52.0, 24.0};
    ButtonTracker tracker;
    tracker.Handle(ButtonTracker::Event::Down, {26.0, 12.0}, BorderShape::Capsule, size);
    CHECK_FALSE(tracker.Handle(ButtonTracker::Event::Up, {90.0, 12.0}, BorderShape::Capsule, size));
    CHECK(tracker.State() == InteractionState::Idle);

    tracker.Handle(ButtonTracker::Event::Down, {26.0, 12.0}, BorderShape::Capsule, size);
    tracker.Handle(ButtonTracker::Event::Leave, {26.0, 12.0}, BorderShape::Capsule, size);
    CHECK(tracker.State() == InteractionState::Idle);
    CHECK_FALSE(tracker.Handle(ButtonTracker::Event::Up, {26.0, 12.0}, BorderShape::Capsule, size));
}

TEST_CASE("ButtonTracker: the maximum edge is outside the bounds") {
    const Size size{52.0, 24.0};
    ButtonTracker tracker;
    tracker.Handle(ButtonTracker::Event::Down, {26.0, 12.0}, BorderShape::Capsule, size);
    CHECK_FALSE(tracker.Handle(ButtonTracker::Event::Up, {52.0, 12.0}, BorderShape::Capsule, size));
}
