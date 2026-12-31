#pragma once

// A Wayland pointer: where it is, its buttons, its shape, and what it scrolls and pinches. All calls from the host's thread.
#include <Glassier/Runtime/Input.h>
#include <Glassier/Types.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include <cursor-shape-v1-client-protocol.h>

struct wl_pointer;
struct wl_surface;
struct zwp_pointer_gestures_v1;

namespace Glassier::Platform {

// A frame of the pointer's scroll, whole. By Wayland's axis, vertical and horizontal.
struct PointerScroll {
    bool finger = false, stopped = false;
    std::array<double, 2> points{};
    std::array<int, 2> turned{};   // 120ths of a notch
};

// A pointer's scroll as the events of a view: the touchpad's pan as a gesture in points, the wheel in lines.
class ScrollGesture {
public:
    std::vector<Runtime::ScrollEvent> Of(const PointerScroll& told, bool shift);
    void Reset() { panning_ = false; }

private:
    bool panning_ = false;
};

struct PointerEvents {
    // The points are the surface's own.
    std::function<void(const wl_surface* over, Point at)> enter;
    std::function<void()> leave;
    std::function<void(Point at)> move;
    std::function<void(int button, bool down, std::uint32_t serial)> press;   // 0 left, 1 right, 2 middle
    std::function<void(const PointerScroll&)> scroll;
    std::function<void(const Runtime::ScrollEvent&)> pinch;   // a scroll with Control held
};

class WaylandPointer {
public:
    // Takes the pointer, which it releases. Without `shapes` its shape is the compositor's, without `gestures` it pinches nothing.
    WaylandPointer(wl_pointer* pointer, wp_cursor_shape_manager_v1* shapes, zwp_pointer_gestures_v1* gestures, PointerEvents events);
    ~WaylandPointer();
    WaylandPointer(const WaylandPointer&) = delete;
    WaylandPointer& operator=(const WaylandPointer&) = delete;
    // Asked for when it changes, and again with each surface the pointer comes to.
    void SetShape(wp_cursor_shape_device_v1_shape shape);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
