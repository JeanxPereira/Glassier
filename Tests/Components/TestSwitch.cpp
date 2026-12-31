// The switch (Components/Switch.h) against Notes\DesignLibrary\GlassSwitch.md: its sizes, its look at rest and pressed, NSSwitch's
// tracking, the two animations of a click, and its input through the Runtime.
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Switch.h>

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components;
using Event = SwitchTracker::Event;

namespace {

SwitchDrawing Drawing(bool on, InteractionState state = InteractionState::Idle) {
    SwitchDrawing drawing;
    drawing.on = on, drawing.interaction = state;
    return drawing;
}

constexpr Size kTrack{54.0, 24.0};

// A switch whose value the test keeps, in a Graph with a router.
struct Root {
    std::shared_ptr<std::vector<bool>> asked;
    bool enabled = true;
    Runtime::State<bool> on = false;
    Runtime::Element body() {
        auto state = std::make_shared<Runtime::State<bool>>(on);
        Runtime::Element one = Switch(*on, [state, asked = asked](bool value) { asked->push_back(value), *state = value; });
        return Runtime::HStack({}, std::move(one).Environment<IsEnabledKey>(enabled), Switch(true));
    }
};

struct Rig {
    std::shared_ptr<std::vector<bool>> asked = std::make_shared<std::vector<bool>>();
    Runtime::Graph graph;
    Runtime::InputRouter router;
    explicit Rig(bool enabled = true) : graph(Runtime::Element(Root{asked, enabled})) { Frame(); }
    const SwitchDrawing Frame(std::size_t i = 0) {
        graph.Update();
        graph.Layout({300, 100});
        const Runtime::DrawList list = graph.Draw();
        router.SetList(list, {10.0, 20.0});
        return *static_cast<const SwitchDrawing*>(list[i].payload.get());
    }
    Point At(double x) { return {10.0 + x, 32.0}; }
};

} // namespace

TEST_CASE("Switch: the track, the knob and its padding by size class and display scale") {
    CHECK(SwitchTrackSize(MacSizeClass::Medium).width == 54.0);
    CHECK(SwitchTrackSize(MacSizeClass::XLarge).height == 36.0);
    CHECK(SwitchKnobSize(MacSizeClass::Medium, 1.0).width == 32.0);
    CHECK(SwitchKnobSize(MacSizeClass::Mini, 1.0).height == 14.0);
    CHECK(SwitchKnobSize(MacSizeClass::Mini, 2.0).height == 13.0);
    CHECK(SwitchKnobPadding(MacSizeClass::Mini, 2.0) == 1.5);
    CHECK(SwitchKnobPadding(MacSizeClass::XLarge, 2.0) == 3.0);
    for (const int i : {0, 1, 2, 3, 4, 7})   // the knob is as far from the track's top as from its end, but for two compatibility sizes
        for (const double scale : {1.0, 2.0}) {
            CAPTURE(i);
            const auto c = static_cast<MacSizeClass>(i);
            CHECK((SwitchTrackSize(c).height - SwitchKnobSize(c, scale).height) * 0.5 == SwitchKnobPadding(c, scale));
        }
}

TEST_CASE("Switch: at rest the track's fills and the white knob at its end, pressed the glass knob 1.55 times as large") {
    const SwitchLook off = SwitchLookOf(Drawing(false), SwitchRestPose(Drawing(false)), {5.0, 7.0}, 1.0);
    REQUIRE(off.parts.size() == 2);   // .quaternary and the knob
    CHECK(off.parts[0].color.a == HierarchicalColor(HierarchicalLevel::Quaternary, Appearance::Light).a);
    CHECK(off.parts[0].frame.width == 54.0);
    CHECK(off.parts[1].frame.x == 7.0);
    CHECK(off.parts[1].frame.y == 9.0);
    CHECK(off.parts[1].shadows.size() == 2);
    CHECK_FALSE(off.glass.has_value());
    const SwitchLook on = SwitchLookOf(Drawing(true), SwitchRestPose(Drawing(true)), {0.0, 0.0}, 1.0);
    REQUIRE(on.parts.size() == 4);   // the accent, .quaternary, the accent at 0.75, the knob
    CHECK(on.parts[0].color.b == 1.0f);
    CHECK(on.parts[2].opacity == 0.75);
    CHECK(on.parts[3].frame.x == 20.0);
    SwitchDrawing behind = Drawing(true);
    behind.appearsActive = false;
    CHECK(SwitchLookOf(behind, SwitchRestPose(behind), {0.0, 0.0}, 1.0).parts[0].color.b == 0.0f);   // no tint in an inactive window
    const SwitchDrawing pressed = Drawing(true, InteractionState::Pressed);
    const SwitchLook held = SwitchLookOf(pressed, SwitchRestPose(pressed), {0.0, 0.0}, 2.0);
    REQUIRE(held.glass.has_value());
    CHECK_FALSE(held.glass->over.has_value());
    CHECK(held.glass->shape.configuration.Width == doctest::Approx(49.6));
    CHECK(held.glass->shape.configuration.Height == doctest::Approx(31.0));
    CHECK(held.parts.size() == 4);   // the pressed layer; no white knob
}

TEST_CASE("SwitchTracker: a click toggles; one that ends outside does not") {
    SwitchTracker tracker;
    CHECK_FALSE(tracker.Handle(Event::Down, {10, 12}, kTrack, false).has_value());
    CHECK(tracker.Highlighted());
    CHECK(tracker.Handle(Event::Up, {10, 12}, kTrack, false) == std::optional<bool>(true));
    CHECK_FALSE(tracker.Highlighted());
    tracker.Handle(Event::Down, {10, 12}, kTrack, false);
    CHECK_FALSE(tracker.Handle(Event::Up, {10, 90}, kTrack, false).has_value());
    tracker.Handle(Event::Down, {10, 12}, kTrack, false);
    tracker.Handle(Event::Cancel, {10, 12}, kTrack, false);
    CHECK_FALSE(tracker.Handle(Event::Up, {10, 12}, kTrack, false).has_value());
    CHECK_FALSE(tracker.Handle(Event::Down, {60, 12}, kTrack, false).has_value());
    CHECK_FALSE(tracker.Highlighted());
}

TEST_CASE("SwitchTracker: a drag from the knob carries it over past the middle, and back") {
    SwitchTracker tracker;
    tracker.Handle(Event::Down, {10, 12}, kTrack, false);
    tracker.Handle(Event::Move, {26, 12}, kTrack, false);
    CHECK_FALSE(tracker.Presented().has_value());
    tracker.Handle(Event::Move, {27, 12}, kTrack, false);
    CHECK(tracker.Presented() == std::optional<bool>(true));
    tracker.Handle(Event::Move, {80, 70}, kTrack, false);   // outside the track the drag goes on
    CHECK(tracker.Highlighted());
    CHECK(tracker.Handle(Event::Up, {80, 70}, kTrack, false) == std::optional<bool>(true));
    tracker.Handle(Event::Down, {10, 12}, kTrack, false);
    tracker.Handle(Event::Move, {40, 12}, kTrack, false);
    tracker.Handle(Event::Move, {12, 12}, kTrack, false);
    CHECK_FALSE(tracker.Handle(Event::Up, {12, 12}, kTrack, false).has_value());   // carried over and back: no toggle
}

TEST_CASE("SwitchTracker: a press on the far side moves the state by distance, 0.4 of the track") {
    SwitchTracker tracker;
    tracker.Handle(Event::Down, {40, 12}, kTrack, false);
    CHECK_FALSE(tracker.Presented().has_value());
    tracker.Handle(Event::Move, {61, 12}, kTrack, false);   // 21 of 21.6
    CHECK_FALSE(tracker.Presented().has_value());
    tracker.Handle(Event::Move, {62, 12}, kTrack, false);
    CHECK(tracker.Presented() == std::optional<bool>(true));
}

TEST_CASE("SwitchMotion: the press grows over easeInOut 0.2, the release that toggles moves everything on the spring") {
    SwitchMotion motion;
    motion.Step(Drawing(false), 0.0);
    CHECK_FALSE(motion.NeedsFrame());
    motion.Step(Drawing(false, InteractionState::Pressed), 0.0);
    SwitchPose pose = motion.Step(Drawing(false, InteractionState::Pressed), 0.1);
    CHECK(pose.pressed == 0.5);
    CHECK(pose.on == 0.0);
    for (int i = 0; i < 20; ++i) pose = motion.Step(Drawing(false, InteractionState::Pressed), 0.1 + 0.01 * i);
    motion.Step(Drawing(false, InteractionState::Pressed), 0.4);
    motion.Step(Drawing(true), 0.4);
    Runtime::Spring spring({0.47, 0.7}, 0.0);
    spring.SetTarget(1.0);
    double top = 0.0;
    for (int i = 1; i <= 240; ++i) {
        pose = motion.Step(Drawing(true), 0.4 + i * 0.01);
        spring.Advance(0.01);
        top = std::max(top, pose.on);
        if (i < 40) CHECK(pose.on == doctest::Approx(spring.Value()).epsilon(0.05));
        if (i < 40) CHECK(pose.pressed == doctest::Approx(1.0 - pose.on).epsilon(0.05));
    }
    CHECK(top > 1.02);
    CHECK(pose.on == 1.0);
    CHECK(pose.pressed == 0.0);
    CHECK_FALSE(motion.NeedsFrame());
}

TEST_CASE("Switch on the Runtime: a click and the keys ask for the state, a disabled one takes neither") {
    Rig rig;
    CHECK(rig.router.Pointer(Runtime::PointerPhase::Down, rig.At(10)));
    CHECK(rig.Frame().interaction == InteractionState::Pressed);
    CHECK(rig.router.Pointer(Runtime::PointerPhase::Move, rig.At(45)));
    CHECK(rig.Frame().on);   // the drag shows the other state before the release asks for it
    CHECK(rig.asked->empty());
    rig.router.Pointer(Runtime::PointerPhase::Up, rig.At(45));
    CHECK(*rig.asked == std::vector<bool>{true});
    CHECK(rig.Frame().on);
    CHECK(rig.Frame().interaction == InteractionState::Idle);
    CHECK_FALSE(rig.router.KeyEvent(Runtime::Key::Tab, Runtime::KeyPhase::Down));   // keyboard navigation is off by default
    rig.router.SetFullKeyboardAccess(true);
    CHECK(rig.router.KeyEvent(Runtime::Key::Tab, Runtime::KeyPhase::Down));
    CHECK(rig.router.FocusedFrame()->x == 10.0);
    CHECK(rig.router.KeyEvent(Runtime::Key::Space, Runtime::KeyPhase::Down));
    CHECK_FALSE(rig.Frame().on);
    rig.router.KeyEvent(Runtime::Key::Right, Runtime::KeyPhase::Down);
    rig.Frame();
    rig.router.KeyEvent(Runtime::Key::Right, Runtime::KeyPhase::Down);   // already on
    CHECK(*rig.asked == std::vector<bool>{true, false, true});
    rig.router.KeyEvent(Runtime::Key::Tab, Runtime::KeyPhase::Down);
    CHECK(rig.router.FocusedFrame()->x > 60.0);
    rig.router.KeyEvent(Runtime::Key::Tab, Runtime::KeyPhase::Down);
    CHECK(rig.router.FocusedFrame()->x == 10.0);
    Rig off(false);
    off.router.Pointer(Runtime::PointerPhase::Down, off.At(10));
    off.router.Pointer(Runtime::PointerPhase::Up, off.At(10));
    CHECK(off.asked->empty());
    CHECK(off.Frame().interaction == InteractionState::Disabled);
}
