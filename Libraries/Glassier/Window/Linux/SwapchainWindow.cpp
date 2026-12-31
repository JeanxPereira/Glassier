#include "SwapchainWindow.h"

#include <algorithm>

#include <vulkan/vulkan_wayland.h>

namespace Glassier::Platform {

namespace {

//@own: a failed call's name and its VkResult
bool Fail(std::string* error, const char* call, VkResult result) {
    if (error != nullptr) *error = std::string(call) + " failed: VkResult " + std::to_string(static_cast<int>(result));
    return false;
}

//@own: a whole colour image from one layout to another, everything before it finished
void Transition(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to) {
    VkImageMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barrier.srcStageMask = barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.oldLayout = from, barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
}

} // namespace

//@own: a Vulkan surface over the Wayland one, checked for the queue and the format, and the semaphores its images are acquired with
std::unique_ptr<SwapchainWindow> SwapchainWindow::Create(std::shared_ptr<GpuDevice> gpu, wl_display* display, wl_surface* surface, std::string* error) {
    std::unique_ptr<SwapchainWindow> window(new SwapchainWindow());
    window->gpu_ = std::move(gpu);
    const GpuDevice& device = *window->gpu_;
    const auto create = reinterpret_cast<PFN_vkCreateWaylandSurfaceKHR>(vkGetInstanceProcAddr(device.Instance(), "vkCreateWaylandSurfaceKHR"));
    VkWaylandSurfaceCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR;
    info.display = display;
    info.surface = surface;
    VkResult result = create != nullptr ? create(device.Instance(), &info, nullptr, &window->surface_) : VK_ERROR_EXTENSION_NOT_PRESENT;
    if (result != VK_SUCCESS) return Fail(error, "vkCreateWaylandSurfaceKHR", result), nullptr;
    VkBool32 supported = VK_FALSE;
    vkGetPhysicalDeviceSurfaceSupportKHR(device.Physical(), device.QueueFamily(), window->surface_, &supported);
    std::uint32_t count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(device.Physical(), window->surface_, &count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(device.Physical(), window->surface_, &count, formats.data());
    const bool bytes = std::ranges::any_of(formats, [](const VkSurfaceFormatKHR& f) { return f.format == VK_FORMAT_B8G8R8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR; });
    if (supported != VK_TRUE || !bytes) return Fail(error, "a BGRA8 swapchain on this surface", VK_ERROR_FORMAT_NOT_SUPPORTED), nullptr;
    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    for (VkSemaphore& each : window->acquired_)
        if ((result = vkCreateSemaphore(device.Device(), &semaphore, nullptr, &each)) != VK_SUCCESS) return Fail(error, "vkCreateSemaphore", result), nullptr;
    return window;
}

//@own: the queue finished, then the swapchain, its semaphores and the surface
SwapchainWindow::~SwapchainWindow() {
    gpu_->WaitIdle();
    Release(chain_, ready_);
    for (const VkSemaphore each : acquired_)
        if (each != VK_NULL_HANDLE) vkDestroySemaphore(gpu_->Device(), each, nullptr);
    if (surface_ != VK_NULL_HANDLE) vkDestroySurfaceKHR(gpu_->Instance(), surface_, nullptr);
}

//@own: a swapchain no work is left on, gone with its images' semaphores
void SwapchainWindow::Release(VkSwapchainKHR chain, std::vector<VkSemaphore>& ready) {
    for (const VkSemaphore each : ready) vkDestroySemaphore(gpu_->Device(), each, nullptr);
    ready.clear();
    if (chain != VK_NULL_HANDLE) vkDestroySwapchainKHR(gpu_->Device(), chain, nullptr);
}

// Mailbox: a present never waits, the host's own frame callbacks pace it.
//@own: a swapchain of the size in the place of the one before
bool SwapchainWindow::Resize(int width, int height, std::string* error) {
    const VkDevice device = gpu_->Device();
    VkSurfaceCapabilitiesKHR able{};
    if (const VkResult r = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu_->Physical(), surface_, &able); r != VK_SUCCESS) return Fail(error, "vkGetPhysicalDeviceSurfaceCapabilitiesKHR", r);
    std::uint32_t count = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_->Physical(), surface_, &count, nullptr);
    std::vector<VkPresentModeKHR> modes(count);
    vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_->Physical(), surface_, &count, modes.data());
    VkSwapchainCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = surface_;
    info.minImageCount = std::max(able.minImageCount, 3u);
    if (able.maxImageCount != 0) info.minImageCount = std::min(info.minImageCount, able.maxImageCount);
    info.imageFormat = VK_FORMAT_B8G8R8A8_UNORM;
    info.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    info.imageExtent = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)};
    info.imageArrayLayers = 1;
    info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    info.preTransform = able.currentTransform;
    info.compositeAlpha = (able.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR) != 0 ? VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR : VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    info.presentMode = std::ranges::find(modes, VK_PRESENT_MODE_MAILBOX_KHR) != modes.end() ? VK_PRESENT_MODE_MAILBOX_KHR : VK_PRESENT_MODE_FIFO_KHR;
    info.clipped = VK_TRUE;
    info.oldSwapchain = chain_;
    gpu_->WaitIdle();
    VkSwapchainKHR made = VK_NULL_HANDLE;
    const VkResult result = vkCreateSwapchainKHR(device, &info, nullptr, &made);
    Release(chain_, ready_);
    chain_ = made;
    width_ = height_ = 0;
    if (result != VK_SUCCESS) return Fail(error, "vkCreateSwapchainKHR", result);
    vkGetSwapchainImagesKHR(device, chain_, &count, nullptr);
    images_.resize(count);
    vkGetSwapchainImagesKHR(device, chain_, &count, images_.data());
    VkSemaphoreCreateInfo semaphore{};
    semaphore.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    ready_.assign(count, VK_NULL_HANDLE);
    for (VkSemaphore& each : ready_)
        if (const VkResult r = vkCreateSemaphore(device, &semaphore, nullptr, &each); r != VK_SUCCESS) return Fail(error, "vkCreateSemaphore", r);
    width_ = width, height_ = height;
    return true;
}

//@own: the next image acquired, the window's picture copied into it after its last render, and the image presented
bool SwapchainWindow::Show(GpuSurface& window, std::string* error) {
    if ((window.Width() != width_ || window.Height() != height_) && !Resize(window.Width(), window.Height(), error)) return false;
    std::uint32_t index = 0;
    VkSemaphore acquired = VK_NULL_HANDLE;
    for (int tries = 0;; ++tries) {
        acquired = acquired_[nextAcquire_];
        const VkResult result = vkAcquireNextImageKHR(gpu_->Device(), chain_, UINT64_MAX, acquired, VK_NULL_HANDLE, &index);
        if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR) break;
        if (result != VK_ERROR_OUT_OF_DATE_KHR || tries > 0) return Fail(error, "vkAcquireNextImageKHR", result);
        if (!Resize(window.Width(), window.Height(), error)) return false;
    }
    nextAcquire_ = (nextAcquire_ + 1) % kAcquires;
    const auto copy = [&](VkCommandBuffer commands) {
        Transition(commands, images_[index], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkImageCopy whole{};
        whole.srcSubresource = whole.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        whole.extent = {static_cast<std::uint32_t>(width_), static_cast<std::uint32_t>(height_), 1};
        vkCmdCopyImage(commands, window.Image(), VK_IMAGE_LAYOUT_GENERAL, images_[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &whole);
        Transition(commands, images_[index], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    };
    if (!window.RenderBetween(copy, acquired, ready_[index], error)) return false;
    VkPresentInfoKHR present{};
    present.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &ready_[index];
    present.swapchainCount = 1;
    present.pSwapchains = &chain_;
    present.pImageIndices = &index;
    const VkResult result = gpu_->Present(present);
    if (result == VK_ERROR_OUT_OF_DATE_KHR) width_ = height_ = 0;   // the next picture takes a new one
    else if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR) return Fail(error, "vkQueuePresentKHR", result);
    return true;
}

} // namespace Glassier::Platform
