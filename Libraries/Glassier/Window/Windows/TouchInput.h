#pragma once

#include <Glassier/Runtime/Touch.h>
#include <Glassier/Window/WindowHost.h>

#include <windows.h>

#include <functional>

// The fingers on a window's screen (WM_POINTER with PT_TOUCH) to a TouchRouter. A finger that is taken here makes no mouse messages; a pen and
// a touchpad are left to the system's. Over the title bar and the edges the system has the finger, as it has the mouse.
namespace Glassier::Platform {

class TouchInput {
public:
    struct Sinks {
        std::function<Runtime::TouchTarget(Point)> target;
        std::function<void(const PointerEvent&)> pointer;
        std::function<void(const ScrollEvent&)> scroll;
        std::function<void(const Runtime::TransformEvent&)> transform;
    };
    TouchInput();
    // The window, a timer of its that is free, and its pixels to a point.
    void Attach(HWND window, UINT_PTR timer, std::function<double()> scale, Sinks sinks);
    // A WM_POINTER message; true when it was a finger's.
    bool OnMessage(UINT message, WPARAM wp);
    void OnTimer();

private:
    void Wait();
    HWND window_ = nullptr;
    UINT_PTR timer_ = 0;
    std::function<double()> scale_;
    Sinks sinks_;
    Runtime::TouchRouter router_;
};

} // namespace Glassier::Platform
