#pragma once

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/GpuSurface.h>
#include <Glassier/Render/DrawRecords.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Glassier::Platform {

// What a monitor shows, kept on the GPU: a rectangle of the monitor a point is on, copied into a surface Vulkan reads. Where the system can
// leave windows out of the picture (LeavesOut) a window sees what lies behind it and other captures see the window; else it is the desktop's
// duplication (of a monitor of the GpuDevice's adapter), and the window has to keep itself out of every capture for that. All calls from one
// thread; the next picture is waited for on another, which sleeps while nothing on the monitor changes.
class ScreenCapture {
public:
    // Whether windows can be left out of the picture, without which `without` says nothing.
    static bool LeavesOut();
    // `without`: the windows (HWNDs) that are not in the picture; each must have been shown once. `x`, `y` on the virtual screen, in pixels.
    // `arrived` is called on another thread when a picture waits for Acquire, and not again before it was taken.
    static std::unique_ptr<ScreenCapture> Create(std::shared_ptr<GpuDevice> gpu, int x, int y, std::vector<void*> without, std::function<void()> arrived, std::string* error);
    ~ScreenCapture();
    ScreenCapture(const ScreenCapture&) = delete;
    ScreenCapture& operator=(const ScreenCapture&) = delete;

    // The rectangle, in the virtual screen's pixels; it must lie on the monitor.
    bool SetRegion(int x, int y, int width, int height, std::string* error);
    // Other windows left out from now on.
    bool LeaveOut(std::vector<void*> windows, std::string* error);
    // The part of the rectangle, from its corner, whose changes Acquire answers; all of it without one. What changes past it is kept, and
    // answered once a wider part is watched.
    void Watch(std::optional<Render::Bounds> part);
    enum class Result : std::uint8_t { Unchanged, Changed, Failed };
    // The newest picture, waited for at most `milliseconds`: Changed when something watched changed since the last call (always
    // the first time). A lost duplication (another mode, the secure desktop) is made again and answers Unchanged until it is back.
    Result Acquire(unsigned milliseconds, std::string* error);
    // The rectangle as it was last copied: sRGB bytes, or linear halves when the compositor works in them (it manages colour, or the
    // monitor is in HDR), with the standard white at White().
    GpuSurface& Surface();
    // The box, from the rectangle's corner, of what the last Changed answered: what the system says changed of the watched part.
    Render::Bounds Changes() const;
    // What Surface() has that no Changed has answered, what is past the watched part too, answered by this; no newer picture is taken.
    std::optional<Render::Bounds> Owed();
    double White() const;
    // Whether the system composes the monitor in linear light (it manages colour, or HDR is on), else in the encoded values.
    bool Linear() const;
    // Both asked of the system again: the display changed.
    void RefreshColor();

private:
    ScreenCapture();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
