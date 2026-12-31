#include "WaylandDragIcon.h"

#include "SwapchainWindow.h"
#include "WaylandHandle.h"

#include <Glassier/Render/GpuSurface.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <utility>

#include <viewporter-client-protocol.h>
#include <wayland-client.h>

namespace Glassier::Platform {

struct WaylandDragIcon::Impl {
    std::shared_ptr<GpuDevice> gpu;
    wl_display* display = nullptr;
    wl_compositor* compositor = nullptr;
    wp_viewporter* viewporter = nullptr;
    std::unique_ptr<WindowRenderer> renderer;
    std::unique_ptr<GpuSurface> canvas;
    Owned<wl_surface, wl_surface_destroy> surface;
    Owned<wp_viewport, wp_viewport_destroy> viewport;
    std::unique_ptr<SwapchainWindow> swapchain;
};

//@own: nothing shown yet
WaylandDragIcon::WaylandDragIcon(std::shared_ptr<GpuDevice> gpu, wl_display* display, wl_compositor* compositor, wp_viewporter* viewporter) : impl_(std::make_unique<Impl>()) {
    impl_->gpu = std::move(gpu), impl_->display = display, impl_->compositor = compositor, impl_->viewporter = viewporter;
}
//@own: with its surface
WaylandDragIcon::~WaylandDragIcon() { Hide(); }

//@own: see the header
wl_surface* WaylandDragIcon::Make() {
    Hide();
    impl_->surface.reset(wl_compositor_create_surface(impl_->compositor));
    return impl_->surface.get();
}

//@own: the picture drawn once, its corner as far from the pointer as it was from the press
bool WaylandDragIcon::Show(const DragPicture& picture, double scale, std::string* error) {
    constexpr int kLargestDispatch = 64 * 65535;   // the texels a hand-off's one dispatch may have
    Impl& impl = *impl_;
    if (!impl.surface) return true;
    if (!impl.renderer && !(impl.renderer = WindowRenderer::Create(impl.gpu, error))) return false;
    const int step = PointStep(scale);
    const auto points = [&](double v) { return std::max(static_cast<int>(std::ceil(v / step - 1e-6)) * step, step); };
    const int across = points(picture.frame.width), down = points(picture.frame.height);
    const int width = static_cast<int>(std::lround(across * scale)), height = static_cast<int>(std::lround(down * scale));
    if (!impl.renderer->Resize(width, height, error)) return false;
    impl.renderer->SetDeviceScale(scale);
    // What the draw does not support is thrown by name, and an exception may not cross the reading of the events.
    try {
        WindowRenderer::Drawn drawn;
        const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        if (!picture.layers(*impl.renderer, scale, error) || !impl.renderer->Draw(now, &drawn, error)) return false;
    } catch (const std::exception& e) {
        if (error != nullptr) *error = e.what();
        return false;
    }
    if (!impl.canvas || impl.canvas->Width() != width || impl.canvas->Height() != height) {
        impl.canvas.reset();
        if (!(impl.canvas = GpuSurface::Create(impl.gpu, width, height, error, GpuSurface::Kind::Screen))) return false;
    }
    const int rows = std::max(1, kLargestDispatch / width);
    for (int y = 0; y < height; y += rows)
        if (!impl.renderer->HandOffAt(-1, {0, y, width, std::min(rows, height - y)}, *impl.canvas, 0, y, error)) return false;
    if (!(impl.swapchain = SwapchainWindow::Create(impl.gpu, impl.display, impl.surface.get(), error))) return false;
    impl.viewport.reset(wp_viewporter_get_viewport(impl.viewporter, impl.surface.get()));
    wp_viewport_set_destination(impl.viewport.get(), across, down);
    // An older compositor puts its corner at the pointer.
    if (wl_surface_get_version(impl.surface.get()) >= WL_SURFACE_OFFSET_SINCE_VERSION)
        wl_surface_offset(impl.surface.get(), static_cast<int>(std::lround(picture.frame.x - picture.pressed.x)), static_cast<int>(std::lround(picture.frame.y - picture.pressed.y)));
    return impl.swapchain->Show(*impl.canvas, error);
}

//@own: see the header
void WaylandDragIcon::Hide() { impl_->swapchain.reset(), impl_->viewport.reset(), impl_->surface.reset(); }

} // namespace Glassier::Platform
