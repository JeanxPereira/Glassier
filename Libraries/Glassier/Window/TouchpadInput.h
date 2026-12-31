#pragma once

#include <Glassier/Window/WindowHost.h>

#include <functional>
#include <memory>

// A precision touchpad's pan as the phases of a gesture, from Direct Manipulation (Windows; Glassier's own: macOS gets the phases
// in NSEvent). A precision touchpad's smooth scrolling reaches a window as WM_MOUSEWHEEL messages with small deltas, and its inertia
// as more of them, the gesture's begin and end not told apart; Direct Manipulation tells them (a viewport with the touchpad contact:
// RUNNING while the fingers pan, then READY or INERTIA). The viewport is configured for a translation both ways with no inertia, so
// the system's own coasting never arrives and Components\ScrollPhysics runs macOS's curve instead.
//
// Seams, each named where it is taken:
//   TouchpadDirection  the sign of the pan: the content follows the fingers (a pan down is a positive delta, the content moving down), as
//                      Direct Manipulation reports a translation; not tried against the user's "scroll direction" setting.
//   TouchpadUnverified the path needs a precision touchpad to run; it is built and started without one, and a window with no such device
//                      keeps the wheel messages (fallback by construction: Create returns nothing when Direct Manipulation is unavailable).
namespace Glassier::Platform {

enum class PanPhase { Began, Changed, Ended, Cancelled };

struct TouchpadPan {
    PanPhase phase = PanPhase::Changed;
    double dy = 0.0;      // device pixels since the last event, positive when the content moves down with the fingers
    double dx = 0.0;      // the same across, positive when it moves right
    double seconds = 0.0; // QueryPerformanceCounter time
};

class TouchpadInput {
public:
    // A viewport on `window` (an HWND); nothing when Direct Manipulation cannot be created.
    static std::unique_ptr<TouchpadInput> Create(void* window, std::function<void(const TouchpadPan&)> sink);
    virtual ~TouchpadInput() = default;
    // A WM_POINTERDOWN's wParam: a touchpad contact is given to the viewport.
    virtual void OnPointerDown(unsigned long long wParam) = 0;
    // The window's client size in device pixels.
    virtual void SetSize(int width, int height) = 0;
    // Whether wheel messages are the touchpad's own, already told as pans (a gesture running or just over): they are to be ignored.
    virtual bool ConsumesWheel() const = 0;
};

// A pan as the window host's scroll event: the cursor's place in body points of a window at `scale` and the move in points; false when the cursor cannot be read.
bool ScrollEventOfPan(const TouchpadPan& pan, void* window, double scale, ScrollEvent* event);

} // namespace Glassier::Platform
