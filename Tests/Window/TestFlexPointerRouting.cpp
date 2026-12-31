// How pointer events reach a glass's interactive flex and when its movement is sampled (SwiftUICore 26B131), as
// Notes\SwiftUICore\FlexPointerRouting26B131.md reads them; and the flex over a pointer path on the host clock.

#include <Glassier/Components/FlexPointerRouting.h>

#include <doctest/doctest.h>

#include <cmath>

using namespace Glassier;
using namespace Glassier::Components;

namespace {

using Kind = FlexPointerEvent::Kind;
using Call = FlexGestureStep::Call;

FlexPointerEvent Mouse(Kind kind, double x, double y) {
    return {kind, {x, y}, FlexPointer::Mouse, true};
}

constexpr Rect Frame{10.0, 20.0, 52.0, 24.0};

} // namespace

TEST_CASE("FlexPointerRouting: a press inside the frame begins, a drag translates from it, the release ends") {
    FlexPointerRouter router;
    FlexGestureStep step = router.OnPointer(Mouse(Kind::Down, 36.0, 32.0), Frame);
    CHECK(step.call == Call::Begin);
    CHECK(step.isActive);
    CHECK(step.start.x == 36.0);
    CHECK(step.start.y == 32.0);
    CHECK(step.translation.x == 0.0);
    CHECK(step.pointer == FlexPointer::Mouse);

    step = router.OnPointer(Mouse(Kind::Move, 136.0, 40.0), Frame);
    CHECK(step.call == Call::Drag);
    CHECK(step.isActive);
    CHECK(step.start.x == 36.0);
    CHECK(step.translation.x == 100.0);
    CHECK(step.translation.y == 8.0);

    step = router.OnPointer(Mouse(Kind::Up, 136.0, 40.0), Frame);
    CHECK(step.call == Call::End);
    CHECK_FALSE(step.isActive);
    CHECK(step.start.x == 36.0); // the start the gesture held
    CHECK(step.translation.x == 0.0);
    CHECK_FALSE(router.Streaming());
    CHECK(router.OnPointer(Mouse(Kind::Move, 40.0, 30.0), Frame).call == Call::None); // no stream open
}

TEST_CASE("FlexPointerRouting: a press outside begins when the pointer first moves inside the frame; the maximum edges are outside") {
    FlexPointerRouter router;
    CHECK(router.OnPointer(Mouse(Kind::Down, 0.0, 0.0), Frame).call == Call::None);
    CHECK(router.Streaming());
    CHECK_FALSE(router.Started());
    CHECK(router.OnPointer(Mouse(Kind::Move, 62.0, 30.0), Frame).call == Call::None); // x == maxX
    CHECK(router.OnPointer(Mouse(Kind::Move, 30.0, 44.0), Frame).call == Call::None); // y == maxY
    const FlexGestureStep begin = router.OnPointer(Mouse(Kind::Move, 10.0, 20.0), Frame); // the minimum edges are inside
    CHECK(begin.call == Call::Begin);
    CHECK(begin.start.x == 10.0);
    const FlexGestureStep drag = router.OnPointer(Mouse(Kind::Move, 200.0, 20.0), Frame); // leaving the frame does not end it
    CHECK(drag.call == Call::Drag);
    CHECK(drag.translation.x == 190.0);
}

TEST_CASE("FlexPointerRouting: a press that never entered the frame ends without a call to the flex's state") {
    FlexPointerRouter router;
    router.OnPointer(Mouse(Kind::Down, 0.0, 0.0), Frame);
    const FlexGestureStep end = router.OnPointer(Mouse(Kind::Up, 0.0, 0.0), Frame);
    CHECK(end.call == Call::End);
    CHECK_FALSE(end.isActive);
    CHECK_FALSE(router.Streaming());
}

TEST_CASE("FlexPointerRouting: the mask lets a mouse in only with the pointer feature; a touch is the touch set") {
    FlexPointerRouter touchOnly(FlexAllowedEvents(true, false));
    CHECK(touchOnly.OnPointer(Mouse(Kind::Down, 36.0, 32.0), Frame).call == Call::None);
    CHECK_FALSE(touchOnly.Streaming());
    const FlexGestureStep touch = touchOnly.OnPointer({Kind::Down, {36.0, 32.0}, FlexPointer::Touch, true}, Frame);
    CHECK(touch.call == Call::Begin);
    CHECK(touch.pointer == FlexPointer::Touch);

    FlexPointerRouter none(FlexAllowedEvents(false, false));
    CHECK(none.OnPointer({Kind::Down, {36.0, 32.0}, FlexPointer::Touch, true}, Frame).call == Call::None);
}

TEST_CASE("FlexPointerRouting: only the primary button, and a cancel ends the stream") {
    FlexPointerRouter router;
    CHECK(router.OnPointer({Kind::Down, {36.0, 32.0}, FlexPointer::Mouse, false}, Frame).call == Call::None);
    CHECK_FALSE(router.Streaming());
    router.OnPointer(Mouse(Kind::Down, 36.0, 32.0), Frame);
    const FlexGestureStep end = router.OnPointer(Mouse(Kind::Cancel, 36.0, 32.0), Frame);
    CHECK(end.call == Call::End);
    CHECK_FALSE(end.isActive);
    CHECK_FALSE(router.Streaming());
}

TEST_CASE("FlexPointerRouting: steps drive a GlassFlexState: lift on the press, stretch on the drag, identity on the release") {
    const Size size{52.0, 24.0};
    GlassFlexState flex(GlassFlexSettingsOf(GlassFlexVariant::Automatic, size), size, GlassFlexConfiguration{}, FlexPointer::Mouse);
    FlexPointerRouter router;
    FlexApplyStep(flex, router.OnPointer(Mouse(Kind::Down, 36.0, 32.0), Frame), Frame);
    CHECK(flex.Held());
    CHECK(flex.Target().scaleX == (52.0 + 2.5) / 52.0);
    FlexApplyStep(flex, router.OnPointer(Mouse(Kind::Move, 136.0, 32.0), Frame), Frame);
    CHECK(flex.Target().scaleX > (52.0 + 2.5) / 52.0);
    CHECK(flex.Target().translateX > 0.0);
    FlexApplyStep(flex, router.OnPointer(Mouse(Kind::Up, 136.0, 32.0), Frame), Frame);
    CHECK_FALSE(flex.Held());
    CHECK(flex.Target().scaleX == 1.0);
}

TEST_CASE("FlexMovementSampling: a rule evaluates when Time, Observing or the origin changed, once for the same inputs") {
    FlexMovementSampler sampler;
    FlexMovementUpdate update = sampler.Sample(1.0, {10.0, 20.0}, true);
    CHECK(update.action == FlexMovementUpdate::Action::Sample);
    CHECK(update.time == 1.0);
    CHECK(update.origin.x == 10.0);
    CHECK(sampler.Sample(1.0, {10.0, 20.0}, true).action == FlexMovementUpdate::Action::None);
    CHECK(sampler.Sample(1.0, {12.0, 20.0}, true).action == FlexMovementUpdate::Action::Sample); // the origin moved within the update
    CHECK(sampler.Sample(1.0 + 1.0 / 60.0, {12.0, 20.0}, true).action == FlexMovementUpdate::Action::Sample);
}

TEST_CASE("FlexMovementSampling: observing stopped resets once and the output is zero after") {
    FlexMovementSampler sampler;
    CHECK(sampler.Sample(0.0, {0.0, 0.0}, false).action == FlexMovementUpdate::Action::None); // never observed: nothing to reset
    sampler.Sample(0.1, {0.0, 0.0}, true);
    CHECK(sampler.Sample(0.2, {0.0, 0.0}, false).action == FlexMovementUpdate::Action::Reset);
    CHECK(sampler.Sample(0.3, {0.0, 0.0}, false).action == FlexMovementUpdate::Action::None);
}

TEST_CASE("FlexMovementSampling: a non-zero acceleration asks for the next update at Time plus the graph's interval, when sooner") {
    CHECK_FALSE(FlexMovementSampler::NextUpdate(1.0, {0.0, 0.0}, 1.0 / 60.0, 1e300, 1e300).has_value());
    const auto next = FlexMovementSampler::NextUpdate(1.0, {5.0, 0.0}, 1.0 / 60.0, 1e300, 1e300);
    REQUIRE(next.has_value());
    CHECK(*next == doctest::Approx(1.0 + 1.0 / 60.0));
    // The graph already wants an earlier update, from the views or the gestures: no request.
    CHECK_FALSE(FlexMovementSampler::NextUpdate(1.0, {0.0, 5.0}, 1.0 / 60.0, 1.001, 1e300).has_value());
    CHECK_FALSE(FlexMovementSampler::NextUpdate(1.0, {0.0, 5.0}, 1.0 / 60.0, 1e300, 1.001).has_value());
    // A non-finite interval is 0: the update is asked for at Time itself.
    const auto now = FlexMovementSampler::NextUpdate(1.0, {5.0, 0.0}, INFINITY, 1e300, 1e300);
    REQUIRE(now.has_value());
    CHECK(*now == 1.0);
}

// The movement source over a pointer path (the host clock, 60 Hz): the pointer drags the press across and beyond the glass, and the
// view's origin does not move, so the movement stays zero and the flex is the interaction's alone; the same path with the view
// following the pointer (a knob dragged along its track) gives the movement its acceleration.
TEST_CASE("FlexMovementSampling: the pointer is not the movement source, the view origin is") {
    const Size size{52.0, 24.0};
    auto run = [&](bool viewFollows) {
        GlassFlexState flex(GlassFlexSettingsOf(GlassFlexVariant::Automatic, size), size, GlassFlexConfiguration{}, FlexPointer::Mouse);
        FlexPointerRouter router;
        FlexMovementSampler sampler;
        double time = 0.0;
        double largest = 0.0;
        Point origin{Frame.x, Frame.y};
        for (int frame = 0; frame < 90; ++frame) {
            if (frame > 0) {
                time += 1.0 / 60.0;
                flex.Advance(1.0 / 60.0);
            }
            if (frame == 5) FlexApplyStep(flex, router.OnPointer(Mouse(Kind::Down, 36.0, 32.0), Frame), Frame);
            if (frame > 5 && frame < 60) {
                const double x = 36.0 + (frame - 5) * 4.0;
                FlexApplyStep(flex, router.OnPointer(Mouse(Kind::Move, x, 32.0), Frame), Frame);
                if (viewFollows) origin.x = Frame.x + (frame - 5) * 4.0 * (1.0 + 0.02 * (frame - 5));
            }
            if (frame == 60) FlexApplyStep(flex, router.OnPointer(Mouse(Kind::Up, 250.0, 32.0), Frame), Frame);
            const FlexMovementUpdate update = sampler.Sample(time, origin, flex.Observing());
            if (update.action != FlexMovementUpdate::Action::None) flex.Update(origin);
            largest = std::max(largest, std::abs(flex.Movement().acceleration.x));
        }
        return largest;
    };
    CHECK(run(false) == 0.0);
    CHECK(run(true) > 0.0);
}
