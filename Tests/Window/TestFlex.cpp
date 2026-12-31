#include <Glassier/Runtime/Spring.h>
#include <Glassier/Window/Flex.h>
#include <Glassier/Window/TrafficLightsController.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace Glassier;
using namespace Glassier::Window;
using Type = Platform::PointerEvent::Type;

namespace {

constexpr double kPress = 16.0 / 14.0;
constexpr Point kClose{16.0, 16.0};

Platform::PointerEvent Event(Type type, Point position, int button = 0) {
    return Platform::PointerEvent{type, position, button};
}

// Steps at 60 Hz until nothing needs a frame (at most `limit` seconds); returns the seconds taken.
double Settle(TrafficLightsController& c, double limit = 10.0) {
    double t = 0.0;
    while (c.NeedsFrame() && t < limit) {
        c.Advance(1.0 / 60.0);
        t += 1.0 / 60.0;
    }
    return t;
}

} // namespace

TEST_CASE("flex: no gesture, reduce motion or an empty size leave the target on the identity") {
    const Size size = FlexViewSize();
    CHECK(FlexTarget(false, {50.0, 0.0}, {7.0, 0.0}, size, false).IsIdentity());
    CHECK(FlexTarget(true, {50.0, 0.0}, {7.0, 0.0}, size, true).IsIdentity());
    CHECK(FlexTarget(true, {0.0, 0.0}, {0.0, 0.0}, {0.0, 14.0}, false).IsIdentity());
}

TEST_CASE("flex: the stretch is symmetric: a drag to the left or up mirrors the translation, y swaps the scales") {
    const Size size = FlexViewSize();
    const Point press{7.0, 7.0};
    const Point left{-107.0, 0.0};
    const TrafficLightTransform l = FlexTarget(true, left, FlexInViewPart(press, left, size), size, false);
    const Point right{107.0, 0.0};
    const TrafficLightTransform r = FlexTarget(true, right, FlexInViewPart(press, right, size), size, false);
    CHECK(l.translateX == doctest::Approx(-r.translateX));
    CHECK(l.scaleX == doctest::Approx(r.scaleX));
    const Point up{0.0, -107.0};
    const TrafficLightTransform u = FlexTarget(true, up, FlexInViewPart(press, up, size), size, false);
    CHECK(u.translateY == doctest::Approx(-r.translateX));
    CHECK(u.scaleY == doctest::Approx(r.scaleX));
    CHECK(u.scaleX == doctest::Approx(r.scaleY));
    CHECK(u.translateX == 0.0);
}

TEST_CASE("flex: pressing a button settles at the press scale, and a controller button reports it") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kClose));
    CHECK(c.NeedsFrame());
    Settle(c);
    CHECK_FALSE(c.NeedsFrame());
    const TrafficLightTransform t = c.Visual(0).transform;
    CHECK(t.scaleX == doctest::Approx(kPress).epsilon(1e-12));
    CHECK(t.scaleY == doctest::Approx(kPress).epsilon(1e-12));
    CHECK(t.translateX == 0.0);
    CHECK(c.Visual(1).transform.IsIdentity());
    CHECK(c.Visual(2).transform.IsIdentity());
}

TEST_CASE("flex: the release overshoots below 1 and rings out, on the spring of response 0.355 and damping 0.4") {
    TrafficLightsController c;
    Runtime::Spring ref({0.355, 0.4}, 1.0);
    c.OnPointer(Event(Type::Down, kClose));
    ref.SetTarget(kPress);
    for (int i = 0; i < 180; ++i) {
        c.Advance(1.0 / 60.0);
        ref.Advance(1.0 / 60.0);
        CHECK(c.Visual(0).transform.scaleX == doctest::Approx(ref.Value()).epsilon(1e-12));
    }
    CHECK(c.Visual(0).transform.scaleX == doctest::Approx(kPress).epsilon(1e-12));
    ref.SetTarget(1.0);
    c.OnPointer(Event(Type::Up, kClose));
    double minimum = 10.0, peak = 0.0, t = 0.0;
    int steps = 0;
    while (c.NeedsFrame() && steps < 1200) {
        c.Advance(1.0 / 60.0);
        ref.Advance(1.0 / 60.0);
        t += 1.0 / 60.0;
        ++steps;
        const double scaleX = c.Visual(0).transform.scaleX;
        CHECK(scaleX == doctest::Approx(ref.Value()).epsilon(1e-12));
        minimum = std::min(minimum, scaleX);
        peak = std::max(peak, scaleX);
    }
    CHECK(minimum < 1.0);
    CHECK(minimum > 0.9);
    CHECK(peak <= kPress);
    CHECK_FALSE(c.NeedsFrame());
    CHECK(c.Visual(0).transform.IsIdentity());
    CHECK(t < 5.0);
}

TEST_CASE("flex: a cancel releases the flex like a release") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kClose));
    Settle(c);
    c.OnPointer(Event(Type::Cancel, {}));
    Settle(c);
    CHECK(c.Visual(0).transform.IsIdentity());
}

TEST_CASE("flex: a press on a disabled button flexes nothing, and disabling a held button ends the flex at once") {
    TrafficLightsController c;
    c.SetEnabled(0, false);
    c.OnPointer(Event(Type::Down, kClose));
    CHECK(c.Visual(0).transform.IsIdentity());
    c.SetEnabled(0, true);
    c.OnPointer(Event(Type::Down, kClose));
    Settle(c);
    c.SetEnabled(0, false);
    CHECK(c.Visual(0).transform.IsIdentity());
}

TEST_CASE("flex: reduce motion keeps the transform on the identity") {
    TrafficLightsController c;
    c.SetReduceMotion(true);
    c.OnPointer(Event(Type::Down, kClose));
    c.OnPointer(Event(Type::Move, {kClose.x + 107.0, kClose.y}));
    Settle(c);
    CHECK(c.Visual(0).transform.IsIdentity());
}

TEST_CASE("flex: a frame is asked for until all four springs have ended") {
    TrafficLightsController c;
    c.OnPointer(Event(Type::Down, kClose));
    c.OnPointer(Event(Type::Move, {kClose.x + 60.0, kClose.y - 40.0}));
    Settle(c);
    c.OnPointer(Event(Type::Up, {kClose.x + 60.0, kClose.y - 40.0}));
    // Hold the hover (the pointer is outside the group, so the glyph and press springs finish early); only the flex springs are left running.
    bool sawFlexOnly = false;
    for (int i = 0; i < 1200 && c.NeedsFrame(); ++i) {
        c.Advance(1.0 / 60.0);
        if (!c.Visual(0).transform.IsIdentity()) {
            CHECK(c.NeedsFrame());
            sawFlexOnly = true;
        }
    }
    CHECK(sawFlexOnly);
    CHECK_FALSE(c.NeedsFrame());
    CHECK(c.Visual(0).transform.IsIdentity());
}
