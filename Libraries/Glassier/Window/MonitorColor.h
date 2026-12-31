#pragma once

#include <functional>
#include <memory>

namespace Glassier::Platform {

// How the system composes a monitor.
struct MonitorColor {
    double white = 1.0;    // where it puts the standard white in scRGB: over 1 on a monitor in HDR alone, whose 1 is 80 nits
    bool linear = false;   // in linear light (it manages colour, or HDR is on), else in the encoded values
    bool hdr = false;
    bool operator==(const MonitorColor&) const = default;
};

// The colour of a monitor (HMONITOR) as it is now.
MonitorColor ColorOf(void* monitor);

// The colour of the monitor a window (HWND) is on. The system is asked at Refresh and Moved alone, but on a monitor in HDR it also tells
// when the user moves the white (Windows 11): `changed` is then called on the window's thread, from which the window has to post
// itself a Refresh. All calls from that thread.
class WindowColor {
public:
    WindowColor(void* window, std::function<void()> changed);
    ~WindowColor();
    WindowColor(const WindowColor&) = delete;
    WindowColor& operator=(const WindowColor&) = delete;

    const MonitorColor& Get() const;
    // Asked again: whether it is another.
    bool Refresh();
    // The same, asked only when the window is on another monitor than the last time.
    bool Moved();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
