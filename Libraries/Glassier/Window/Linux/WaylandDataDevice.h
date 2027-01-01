#pragma once

// What a window's seat hands from program to program: the selection, and the drags. A Wayland client reads and offers the selection only over
// the connection of a window with the focus, so each host has one, and the thread's is what ClipboardText and SetClipboardText act on.
#include <Glassier/Runtime/Transfer.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

struct wl_data_device_manager;
struct wl_display;
struct wl_seat;
struct wl_surface;

namespace Glassier::Platform {

class WaylandDataDevice {
public:
    // A drag over one of the connection's surfaces, at a point of it; the answer is what a drop there would do.
    using Drops = std::function<Runtime::DropOperation(Runtime::DropPhase phase, const wl_surface* over, Point at, const Runtime::Transfer& carried)>;

    WaylandDataDevice(wl_display* display, wl_data_device_manager* manager, wl_seat* seat);
    ~WaylandDataDevice();
    WaylandDataDevice(const WaylandDataDevice&) = delete;
    WaylandDataDevice& operator=(const WaylandDataDevice&) = delete;

    // The last press or key's serial, which a selection is offered with.
    void SetSerial(std::uint32_t serial);
    std::string Text();
    bool SetText(std::string text);
    // The same of a picture, as a PNG file's bytes; empty without one.
    std::string Picture();
    bool SetPicture(std::string png);
    bool HasPicture() const;
    std::vector<std::filesystem::path> Files();
    // The selections there have been.
    std::uint64_t Changes() const;
    // The calling thread's, null without a window.
    static WaylandDataDevice* OfThread();

    // Without it no drag is taken.
    void SetDrops(Drops drops);
    // The other program's end of what a drag over the window carries, while it is read; -1 when there is none. ReadDrag once it speaks.
    int Descriptor() const;
    void ReadDrag();

    // A drag out of the press on `origin` with that serial, `icon` under the pointer; false when nothing would tell its end.
    bool StartDrag(const Runtime::Transfer& transfer, wl_surface* origin, wl_surface* icon, std::uint32_t serial);
    void CancelDrag();
    enum class DragState : std::uint8_t { None, Held, Dropped };   // Dropped: until who took it has read it
    DragState Drag() const;
    // What came of the last one, or, while it is read, what is to come of it.
    Runtime::DropOperation DragResult() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
