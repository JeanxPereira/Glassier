#include "WaylandPointer.h"
#include "WaylandHandle.h"

#include <Glassier/Runtime/ScrollPhysics.h>

#include <algorithm>
#include <cmath>
#include <utility>

#include <linux/input-event-codes.h>
#include <pointer-gestures-unstable-v1-client-protocol.h>
#include <wayland-client.h>

namespace Glassier::Platform {

namespace {

constexpr int kLinesPerNotch = 3;
constexpr double kPinchPoints = 100.0;   // ScrollEvent::points of a pinch for each natural logarithm of its scale

} // namespace

struct WaylandPointer::Impl {
    PointerEvents events;
    Owned<wl_pointer, wl_pointer_release> pointer;
    Owned<wp_cursor_shape_device_v1, wp_cursor_shape_device_v1_destroy> cursor;
    Owned<zwp_pointer_gesture_pinch_v1, zwp_pointer_gesture_pinch_v1_destroy> pinch;
    std::uint32_t enterSerial = 0;
    wp_cursor_shape_device_v1_shape shape{};
    PointerScroll scroll;
    std::array<bool, 2> turnedKnown{};
    double pinched = 1.0;

    void Listen();
    void Pinches(zwp_pointer_gestures_v1* gestures);
};

//@own: the pointer's own events
void WaylandPointer::Impl::Listen() {
    static constexpr wl_pointer_listener listener = {
        [](void* data, wl_pointer*, std::uint32_t serial, wl_surface* over, wl_fixed_t x, wl_fixed_t y) {
            auto& impl = *static_cast<Impl*>(data);
            impl.enterSerial = serial, impl.shape = {};
            impl.events.enter(over, {wl_fixed_to_double(x), wl_fixed_to_double(y)});
        },
        [](void* data, wl_pointer*, std::uint32_t, wl_surface*) { static_cast<Impl*>(data)->events.leave(); },
        [](void* data, wl_pointer*, std::uint32_t, wl_fixed_t x, wl_fixed_t y) { static_cast<Impl*>(data)->events.move({wl_fixed_to_double(x), wl_fixed_to_double(y)}); },
        [](void* data, wl_pointer*, std::uint32_t serial, std::uint32_t, std::uint32_t button, std::uint32_t state) {
            const int which = button == BTN_LEFT ? 0 : button == BTN_RIGHT ? 1 : button == BTN_MIDDLE ? 2 : -1;
            if (which >= 0) static_cast<Impl*>(data)->events.press(which, state == WL_POINTER_BUTTON_STATE_PRESSED, serial);
        },
        [](void* data, wl_pointer*, std::uint32_t, std::uint32_t axis, wl_fixed_t value) {
            static_cast<Impl*>(data)->scroll.points[axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL] -= wl_fixed_to_double(value);
        },
        [](void* data, wl_pointer*) {
            auto& impl = *static_cast<Impl*>(data);
            impl.turnedKnown = {};
            impl.events.scroll(std::exchange(impl.scroll, {}));
        },
        [](void* data, wl_pointer*, std::uint32_t source) { static_cast<Impl*>(data)->scroll.finger = source == WL_POINTER_AXIS_SOURCE_FINGER; },
        [](void* data, wl_pointer*, std::uint32_t, std::uint32_t) { static_cast<Impl*>(data)->scroll.stopped = true; },
        [](void* data, wl_pointer*, std::uint32_t axis, std::int32_t notches) {
            auto& impl = *static_cast<Impl*>(data);
            const bool across = axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL;
            if (!impl.turnedKnown[across]) impl.scroll.turned[across] -= 120 * notches;
        },
        [](void* data, wl_pointer*, std::uint32_t axis, std::int32_t value) {
            auto& impl = *static_cast<Impl*>(data);
            const bool across = axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL;
            if (!impl.turnedKnown[across]) impl.scroll.turned[across] = 0;
            impl.scroll.turned[across] -= value, impl.turnedKnown[across] = true;
        },
        [](void*, wl_pointer*, std::uint32_t, std::uint32_t) {},
#ifdef WL_POINTER_WARP_SINCE_VERSION
        [](void*, wl_pointer*, wl_fixed_t, wl_fixed_t) {},
#endif
    };
    wl_pointer_add_listener(pointer.get(), &listener, this);
}

//@own: the touchpad's pinch
void WaylandPointer::Impl::Pinches(zwp_pointer_gestures_v1* gestures) {
    pinch.reset(zwp_pointer_gestures_v1_get_pinch_gesture(gestures, pointer.get()));
    static constexpr zwp_pointer_gesture_pinch_v1_listener pinches = {
        [](void* data, zwp_pointer_gesture_pinch_v1*, std::uint32_t, std::uint32_t, wl_surface*, std::uint32_t) { static_cast<Impl*>(data)->pinched = 1.0; },
        [](void* data, zwp_pointer_gesture_pinch_v1*, std::uint32_t, wl_fixed_t, wl_fixed_t, wl_fixed_t by, wl_fixed_t) {
            auto& impl = *static_cast<Impl*>(data);
            const double to = std::max(wl_fixed_to_double(by), 0.01);
            Runtime::ScrollEvent event;
            event.phase = Runtime::ScrollPhase::Changed;
            event.points = kPinchPoints * std::log(to / impl.pinched);
            event.modifiers.control = true;
            impl.pinched = to;
            impl.events.pinch(event);
        },
        [](void*, zwp_pointer_gesture_pinch_v1*, std::uint32_t, std::uint32_t, std::int32_t) {},
    };
    zwp_pointer_gesture_pinch_v1_add_listener(pinch.get(), &pinches, this);
}

//@own: the pointer listened to
WaylandPointer::WaylandPointer(wl_pointer* pointer, wp_cursor_shape_manager_v1* shapes, zwp_pointer_gestures_v1* gestures, PointerEvents events) : impl_(std::make_unique<Impl>()) {
    impl_->events = std::move(events);
    impl_->pointer.reset(pointer);
    if (shapes != nullptr) impl_->cursor.reset(wp_cursor_shape_manager_v1_get_pointer(shapes, pointer));
    impl_->Listen();
    if (gestures != nullptr) impl_->Pinches(gestures);
}

//@own: defined where Impl is complete
WaylandPointer::~WaylandPointer() = default;

//@own: see the header
void WaylandPointer::SetShape(wp_cursor_shape_device_v1_shape to) {
    if (!impl_->cursor || impl_->shape == to) return;
    impl_->shape = to;
    wp_cursor_shape_device_v1_set_shape(impl_->cursor.get(), impl_->enterSerial, to);
}

// The fingers' momentum is ScrollPhysics' own once the gesture ended, macOS's curve.
//@own: the pan's phases, or the wheel's lines
std::vector<Runtime::ScrollEvent> ScrollGesture::Of(const PointerScroll& told, bool shift) {
    using Runtime::ScrollPhase;
    std::vector<Runtime::ScrollEvent> events;
    Runtime::ScrollEvent event;
    if (told.finger || (panning_ && told.stopped)) {
        if (told.points[0] != 0.0 || told.points[1] != 0.0) {
            event.phase = std::exchange(panning_, true) ? ScrollPhase::Changed : ScrollPhase::Began;
            event.points = told.points[0], event.pointsX = told.points[1];
            events.push_back(event);
        }
        if (told.stopped && std::exchange(panning_, false)) {
            event.phase = ScrollPhase::Ended, event.points = event.pointsX = 0.0;
            events.push_back(event);
        }
        return events;
    }
    if (told.turned[0] == 0 && told.turned[1] == 0) return events;
    event.lines = Components::WheelLinesOf(told.turned[0], kLinesPerNotch), event.linesX = Components::WheelLinesOf(told.turned[1], kLinesPerNotch);
    event.precise = Components::WheelIsPrecise(told.turned[0]) || Components::WheelIsPrecise(told.turned[1]);
    // Shift turns a notched wheel across, as on macOS.
    if (shift && !event.precise && event.linesX == 0.0) std::swap(event.lines, event.linesX);
    events.push_back(event);
    return events;
}

} // namespace Glassier::Platform
