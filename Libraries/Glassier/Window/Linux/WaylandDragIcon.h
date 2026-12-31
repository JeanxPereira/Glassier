#pragma once

// The picture that goes along under the pointer of a drag out of a window: a surface the compositor moves (wl_data_device.start_drag's icon).
// All calls from the host's thread.
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Window/WindowRenderer.h>

#include <memory>
#include <string>

struct wl_compositor;
struct wl_display;
struct wl_surface;
struct wp_viewporter;

namespace Glassier::Platform {

class WaylandDragIcon {
public:
    WaylandDragIcon(std::shared_ptr<GpuDevice> gpu, wl_display* display, wl_compositor* compositor, wp_viewporter* viewporter);
    ~WaylandDragIcon();
    WaylandDragIcon(const WaylandDragIcon&) = delete;
    WaylandDragIcon& operator=(const WaylandDragIcon&) = delete;
    // A bare surface for the drag to begin with; it shows once it has a picture.
    wl_surface* Make();
    bool Show(const DragPicture& picture, double scale, std::string* error);
    // The renderer stays, with the layers of its last picture.
    void Hide();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
