// Fingers on a screen (Runtime/Touch.h): who has one, over what scrolls and over what does not; and how a scroll a finger began goes on
// (Runtime/TouchDeceleration.h), headless.
#include <Glassier/Runtime/ScrollPhysics.h>
#include <Glassier/Runtime/Touch.h>

#include <doctest/doctest.h>

#include <cmath>
#include <numbers>
#include <string>

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

// What a router told, a letter for each: a press's D M U L C and its menu S, a scroll's [ . ] and x, two fingers' ( , ).
struct Told {
    TouchTarget target;
    std::string what;
    Point moved{};
    int clicks = 0;
    TransformEvent last;
    TouchRouter router{{[this](Point) { return target; },
                        [this](PointerPhase phase, Point, int count, KeyModifiers) {
                            what += phase == PointerPhase::Down ? 'D' : phase == PointerPhase::Move ? 'M' : phase == PointerPhase::Up ? 'U' : phase == PointerPhase::Leave ? 'L' : 'C';
                            if (phase == PointerPhase::Down) clicks = count;
                        },
                        [this](Point, KeyModifiers) { what += 'S'; },
                        [this](const ScrollEvent& event) {
                            what += event.phase == ScrollPhase::Began ? '[' : event.phase == ScrollPhase::Changed ? '.' : event.phase == ScrollPhase::Ended ? ']' : 'x';
                            moved.x += event.pointsX, moved.y += event.points;
                        },
                        [this](const TransformEvent& event) { what += event.phase == TouchPhase::Began ? '(' : event.phase == TouchPhase::Moved ? ',' : ')', last = event; }}};
    void Finger(TouchPhase phase, Point at, double time, std::uint32_t id = 1) { router.Touch({id, phase, at, time, {}}); }
};

} // namespace

TEST_CASE("a finger where nothing scrolls presses at once, and leaves as it lifts") {
    Told told;
    told.Finger(TouchPhase::Began, {50, 50}, 0.0);
    CHECK(told.what == "D");
    told.Finger(TouchPhase::Moved, {50, 90}, 0.02);
    told.Finger(TouchPhase::Ended, {50, 90}, 0.04);
    CHECK(told.what == "DMUL");
}

TEST_CASE("over what scrolls a press waits, and a finger that goes along it scrolls") {
    Told told;
    told.target.down = true;
    SUBCASE("a tap is whole, and a second one soon after counts") {
        told.Finger(TouchPhase::Began, {50, 50}, 0.0);
        CHECK(told.what.empty());
        told.Finger(TouchPhase::Ended, {50, 50}, 0.05);
        CHECK(told.what == "DUL");
        told.Finger(TouchPhase::Began, {55, 50}, 0.2);
        told.Finger(TouchPhase::Ended, {55, 50}, 0.25);
        CHECK(told.clicks == 2);
    }
    SUBCASE("the way that began it is not the content's") {
        told.Finger(TouchPhase::Began, {50, 50}, 0.0);
        told.Finger(TouchPhase::Moved, {50, 44}, 0.01);
        CHECK(told.what.empty());
        told.Finger(TouchPhase::Moved, {52, 36}, 0.02);
        told.Finger(TouchPhase::Moved, {52, 30}, 0.03);
        told.Finger(TouchPhase::Ended, {52, 30}, 0.04);
        CHECK(told.what == "[..]");
        CHECK(told.moved.y == doctest::Approx(-10.0));
        CHECK(told.moved.x == doctest::Approx(0.0));
    }
    SUBCASE("a press that was told is taken back, but from a control that keeps it") {
        told.target.keeps = false;
        SUBCASE("keeps") { told.target.keeps = true; }
        told.Finger(TouchPhase::Began, {50, 50}, 0.0);
        CHECK(told.router.Due().value() == doctest::Approx(0.15));
        told.router.Step(0.15);
        CHECK(told.what == "D");
        told.Finger(TouchPhase::Moved, {50, 80}, 0.2);
        CHECK(told.what == (told.target.keeps ? "DM" : "DCL[."));
    }
    SUBCASE("across it, the finger is the content's") {
        told.Finger(TouchPhase::Began, {50, 50}, 0.0);
        told.Finger(TouchPhase::Moved, {70, 52}, 0.02);
        CHECK(told.what == "DM");
    }
    SUBCASE("one that still goes on is stopped, with no press") {
        told.target.scrolling = true;
        told.Finger(TouchPhase::Began, {50, 50}, 0.0);
        told.Finger(TouchPhase::Ended, {50, 50}, 0.05);
        CHECK(told.what == "[]");
    }
}

TEST_CASE("a finger that stays is the other button, and one that has moved is not") {
    Told told;
    told.target.menu = true;
    told.Finger(TouchPhase::Began, {50, 50}, 0.0);
    SUBCASE("stays") {
        told.router.Step(0.5);
        told.Finger(TouchPhase::Ended, {50, 50}, 0.9);
        CHECK(told.what == "DCLS");
    }
    SUBCASE("moves") {
        told.Finger(TouchPhase::Moved, {50, 70}, 0.1);
        CHECK_FALSE(told.router.Due());
    }
}

TEST_CASE("two fingers take the press, and their line turns past a half circle") {
    Told told;
    told.target.transforms = true;
    told.Finger(TouchPhase::Began, {100, 100}, 0.0, 1);
    told.Finger(TouchPhase::Began, {150, 100}, 0.01, 2);
    CHECK(told.what == "DCL(");
    for (int step = 1; step <= 8; ++step) {
        const double angle = step * std::numbers::pi / 6.0;
        told.Finger(TouchPhase::Moved, {100.0 + 100.0 * std::cos(angle), 100.0 + 100.0 * std::sin(angle)}, 0.01 + step * 0.01, 2);
    }
    CHECK(told.last.magnification == doctest::Approx(2.0));
    CHECK(told.last.rotation == doctest::Approx(8.0 * std::numbers::pi / 6.0));
    told.Finger(TouchPhase::Ended, {100, 100}, 0.2, 1);
    told.Finger(TouchPhase::Moved, {10, 10}, 0.21, 2);
    told.Finger(TouchPhase::Ended, {10, 10}, 0.22, 2);
    CHECK(told.what == "DCL(,,,,,,,,)");
}

TEST_CASE("a scroll let go by a finger ends where its speed takes it, whatever the frames") {
    using namespace Glassier::Components;
    const auto run = [](double frame, double maximum, double speed) {
        TouchDeceleration coast(0.0, speed, maximum, true);
        for (double t = frame; !coast.Done() && t < 20.0; t += frame) coast.Advance(t);
        return coast.Position();
    };
    TouchDeceleration once(0.0, 1000.0, 5000.0, true);
    CHECK(run(1.0 / 60.0, 5000.0, 1000.0) == doctest::Approx(once.Destination()).epsilon(0.02));
    CHECK(run(1.0 / 60.0, 5000.0, 1000.0) == doctest::Approx(run(1.0 / 144.0, 5000.0, 1000.0)).epsilon(0.005));
    // Into an edge: past it, and back to it.
    TouchDeceleration coast(0.0, 3000.0, 200.0, true);
    double furthest = 0.0;
    for (double t = 0.016; !coast.Done() && t < 20.0; t += 0.016) coast.Advance(t), furthest = std::max(furthest, coast.Position());
    CHECK(furthest > 210.0);
    CHECK(coast.Position() == doctest::Approx(200.0).epsilon(0.005));
    // To another place than its own.
    for (const double to : {700.0, 30.0, 0.0}) {
        TouchDeceleration aimed(100.0, 1000.0, 5000.0, true);
        aimed.Reach(to);
        for (double t = 0.016; !aimed.Done() && t < 20.0; t += 0.016) aimed.Advance(t);
        CHECK(aimed.Position() == doctest::Approx(to).epsilon(0.02).scale(100.0));
    }
}

TEST_CASE("a scroll by pages goes one page on or back, and no further") {
    using namespace Glassier::Components;
    const auto let = [](double from, double speed) {
        ScrollPhysics physics;
        physics.SetGeometry(320.0, 1600.0), physics.SetOffset(from);
        physics.BeginTouch(0.0);
        for (int i = 1; i <= 6; ++i) physics.ScrollTouch(speed * 0.01, i * 0.01);
        physics.EndTouch(TouchGoesOn(speed, 0.0), 0.06), physics.Page(320.0, 0.06);
        double t = 0.06;
        for (; physics.Coasting() && t < 5.0; t += 0.016) physics.Advance(t);
        CHECK(t < 2.0);
        return physics.Position();
    };
    CHECK(let(320.0, 4000.0) == doctest::Approx(640.0));
    CHECK(let(320.0, -400.0) == doctest::Approx(0.0));
    CHECK(let(320.0, 100.0) == doctest::Approx(320.0));
    CHECK(let(470.0, 200.0) == doctest::Approx(640.0));
    CHECK(let(1280.0, 2000.0) == doctest::Approx(1280.0));
}

TEST_CASE("a scroll view under a finger: the content goes with it, gives way past the end and comes back") {
    using namespace Glassier::Components;
    ScrollPhysics scroll;
    scroll.SetGeometry(400.0, 1000.0);
    scroll.BeginTouch(0.0);
    scroll.ScrollTouch(-100.0, 0.05);
    CHECK(scroll.Position() < 0.0);
    CHECK(scroll.Position() > -100.0);
    scroll.ScrollTouch(100.0, 0.1);
    CHECK(scroll.Position() == doctest::Approx(0.0));
    scroll.ScrollTouch(-100.0, 0.15);
    scroll.EndTouch(false, 1.0);
    for (double t = 1.0; scroll.Animating() && t < 5.0; t += 0.016) scroll.Advance(t);
    CHECK(scroll.Position() == 0.0);
    CHECK_FALSE(scroll.Animating());
    // A finger that rested lifts with no speed.
    scroll.BeginTouch(6.0);
    for (int i = 1; i <= 5; ++i) scroll.ScrollTouch(20.0, 6.0 + i * 0.016);
    CHECK(scroll.TouchSpeed(6.08) == doctest::Approx(1250.0));
    CHECK(scroll.TouchSpeed(6.5) == 0.0);
}
