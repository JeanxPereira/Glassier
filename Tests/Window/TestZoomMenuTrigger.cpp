// When the zoom button's menu opens (Window/ZoomMenuTrigger.h).
#include <Glassier/Window/ZoomMenuTrigger.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Window;
using Type = Platform::PointerEvent::Type;

namespace {

struct Button {
    ZoomMenuTrigger trigger;
    Rect frame = TrafficLightFrames({})[2];
    void At(Type type, double dx, double now, bool live = true) {
        trigger.OnPointer({type, {frame.x + frame.width * 0.5 + dx, frame.y + frame.height * 0.5}, 0}, live, now);
    }
};

} // namespace

TEST_CASE("ZoomMenuTrigger: a pointer that rests on the button opens the menu, one that leaves it does not") {
    Button b;
    b.At(Type::Move, 0.0, 1.0);
    CHECK_FALSE(b.trigger.Due(1.6));
    b.At(Type::Move, 14.0, 1.6);   // off the button, within its exit margin
    CHECK(b.trigger.Due(1.7) == ZoomMenuTrigger::Opened::Hover);
    CHECK_FALSE(b.trigger.Deadline());
    b.At(Type::Move, 40.0, 2.0);
    b.At(Type::Move, 0.0, 3.0);
    b.At(Type::Move, 40.0, 3.5);
    CHECK_FALSE(b.trigger.Due(9.0));
}

TEST_CASE("ZoomMenuTrigger: a click opens nothing, a hold does") {
    Button b;
    b.At(Type::Move, 0.0, 1.0);
    b.At(Type::Down, 0.0, 1.2);
    b.At(Type::Up, 0.0, 1.3);
    b.At(Type::Move, 1.0, 1.4);
    CHECK_FALSE(b.trigger.Due(9.0));
    b.At(Type::Down, 0.0, 10.0);
    CHECK(b.trigger.Due(10.5) == ZoomMenuTrigger::Opened::Held);
    b.At(Type::Move, 40.0, 11.0);
    b.At(Type::Move, 0.0, 12.0, false);   // not the active window's
    CHECK_FALSE(b.trigger.Deadline());
    b.At(Type::Move, 1.0, 13.0);
    CHECK(b.trigger.Due(13.8) == ZoomMenuTrigger::Opened::Hover);
}
