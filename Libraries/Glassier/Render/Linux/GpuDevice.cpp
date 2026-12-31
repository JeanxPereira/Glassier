#include "Render/GpuDeviceImpl.h"

#include <vulkan/vulkan_wayland.h>

namespace Glassier::Platform {

// Vulkan is the whole of it here.
struct GpuDevice::Impl::Native {};

//@own: no device beside Vulkan's; the window does not pick the adapter, the driver's order does (ChoosePhysical)
bool GpuDevice::Impl::FindNative(void*, std::string&) { return true; }

//@own: no device beside Vulkan's
bool GpuDevice::Impl::CreateNative(std::string&) { return true; }

//@own: what a swapchain on a Wayland surface needs
std::span<const char* const> GpuDevice::Impl::InstanceExtensions() {
    static constexpr const char* names[] = {VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME};
    return names;
}

//@own: the windows' swapchains
std::span<const char* const> GpuDevice::Impl::DeviceExtensions() {
    static constexpr const char* names[] = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    return names;
}

//@own: the pictures of the card's own film decoder, taken by their dma-buf (FilmConverter)
std::span<const char* const> GpuDevice::Impl::WantedExtensions() {
    static constexpr const char* names[] = {VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME, VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME, VK_EXT_IMAGE_DRM_FORMAT_MODIFIER_EXTENSION_NAME,
                                            VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME};
    return names;
}

//@own: the first device that is not a processor's: Mesa's device selection puts the one the session is shown by first
VkPhysicalDevice GpuDevice::Impl::ChoosePhysical(const std::vector<VkPhysicalDevice>& devices, std::string& error) const {
    for (const VkPhysicalDevice candidate : devices) {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(candidate, &properties);
        if (properties.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU) return candidate;
    }
    error = "no Vulkan physical device is a GPU";
    return VK_NULL_HANDLE;
}

//@own: nothing tells of a loss before a call fails
bool GpuDevice::Impl::Lost() const { return false; }

} // namespace Glassier::Platform
