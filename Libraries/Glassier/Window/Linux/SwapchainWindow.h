#pragma once

// A Wayland surface's swapchain, fed whole pictures: the window's surface (GpuSurface::Kind::Screen, premultiplied sRGB bytes) copied into
// the next image and presented, which attaches it to the surface and commits it with the surface's pending state. All calls from one thread.
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/GpuSurface.h>

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

struct wl_display;
struct wl_surface;

namespace Glassier::Platform {

class SwapchainWindow {
public:
    static std::unique_ptr<SwapchainWindow> Create(std::shared_ptr<GpuDevice> gpu, wl_display* display, wl_surface* surface, std::string* error);
    ~SwapchainWindow();
    SwapchainWindow(const SwapchainWindow&) = delete;
    SwapchainWindow& operator=(const SwapchainWindow&) = delete;
    // The window's picture on the screen; another size than the last takes a new swapchain.
    bool Show(GpuSurface& window, std::string* error);

private:
    SwapchainWindow() = default;
    bool Resize(int width, int height, std::string* error);
    void Release(VkSwapchainKHR chain, std::vector<VkSemaphore>& ready);

    // More than the copies that may be in flight: a semaphore is taken again only when the copy that waited for it is over.
    static constexpr std::size_t kAcquires = GpuSurface::kRendersInFlight + 2;
    std::shared_ptr<GpuDevice> gpu_;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkSwapchainKHR chain_ = VK_NULL_HANDLE;
    int width_ = 0, height_ = 0;
    std::vector<VkImage> images_;
    std::vector<VkSemaphore> ready_;   // by image: its copy is done
    VkSemaphore acquired_[kAcquires] = {};
    std::size_t nextAcquire_ = 0;
};

} // namespace Glassier::Platform
