#pragma once

// GpuDevice's fields: the Vulkan half every platform shares (GpuDevice.cpp) and the hooks each platform answers.
#include <Glassier/Render/GpuDevice.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace Glassier::Platform {

struct GpuDevice::Impl {
    // The platform's own objects of the adapter (on Windows its DXGI adapter and D3D11 device), released after the Vulkan device.
    struct Native;
    std::shared_ptr<Native> native;

    VkInstance instance = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT messenger = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    uint32_t family = 0;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t apiVersion = 0;
    bool localRead = false;
    std::atomic<bool> refused = false; // a submit answered VK_ERROR_DEVICE_LOST
    std::mutex queueLock;      // held by every submit (Submit)
    std::string name;

    // The pipeline cache, its file, what the file gave and what was last written (or read): a write that would not change the
    // file is skipped.
    VkPipelineCache cache = VK_NULL_HANDLE;
    PipelineCacheIdentity identity;
    std::filesystem::path cachePath;
    std::size_t loadedBytes = 0;
    std::mutex saveMutex;
    std::vector<std::uint8_t> written;
    // The thread that writes the cache once requests stop coming for half a second (RequestPipelineCacheSave).
    std::mutex saverMutex;
    std::condition_variable saverSignal;
    std::thread saver;
    std::chrono::steady_clock::time_point saveDue{};
    bool saveWanted = false, saverStop = false;

    ~Impl();
    // The platform's part (Windows/GpuDevice.cpp, Linux/GpuDevice.cpp): the adapter of the window's monitor; the device of its own on it,
    // made on another thread beside Vulkan's; the extensions its windows need; which physical device it is; whether it was lost.
    bool FindNative(void* window, std::string& error);
    bool CreateNative(std::string& error);
    static std::span<const char* const> InstanceExtensions();
    static std::span<const char* const> DeviceExtensions();
    static std::span<const char* const> WantedExtensions();   // all of them where the device has them all, else none
    VkPhysicalDevice ChoosePhysical(const std::vector<VkPhysicalDevice>& devices, std::string& error) const;
    bool Lost() const;
    bool CreateVulkan(std::string& error);
    void CreateCache();
    bool SaveCache(std::string* error);
    void RequestSave();
    void StopSaver();
};

} // namespace Glassier::Platform
