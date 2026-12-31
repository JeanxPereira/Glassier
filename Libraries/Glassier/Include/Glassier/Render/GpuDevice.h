#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include <volk.h>

#include <Glassier/Render/PipelineCache.h>

#ifdef _WIN32
struct IDXGIFactory2;
struct IDXGIAdapter1;
struct ID3D11Device5;
struct ID3D11DeviceContext4;
#endif

namespace Glassier::Platform {

// The GPU the window's pixels are made on: the adapter that scans out the window's monitor, on Windows opened twice, as a D3D11 device
// (which allocates the images and fences DirectComposition shows and Vulkan imports) and as a Vulkan 1.4 device, on Linux as the latter alone, with one
// graphics queue, timeline semaphores, synchronization2, dynamic rendering and its local read (required: the glass kernels
// read what is beneath them through it), and half arithmetic as the kernels need it (shaderFloat16, storageBuffer16BitAccess,
// and 16-bit operations that round to nearest even: shaderRoundingModeRTEFloat16), and a kernel's discard as SPIR-V's demote
// (shaderDemoteToHelperInvocation). The two are the same adapter, matched by LUID. Every failure names the failing call
// with its HRESULT or VkResult in *error and returns null.
class GpuDevice {
public:
    // `window` picks the monitor (its HWND on Windows); null means the primary monitor.
    static std::shared_ptr<GpuDevice> Create(void* window, std::string* error);
    // The primary monitor's device that the process's windows draw with, whatever thread each runs on: made by the first that asks, gone
    // with the last that holds it, made again when the one held was lost.
    static std::shared_ptr<GpuDevice> Shared(std::string* error);
    ~GpuDevice();
    GpuDevice(const GpuDevice&) = delete;
    GpuDevice& operator=(const GpuDevice&) = delete;

    VkInstance Instance() const;
    VkPhysicalDevice Physical() const;
    VkDevice Device() const;
    VkQueue Queue() const;
    // vkQueueSubmit2 on the queue under the device's lock: the queue is submitted to from more than one thread (the glass's
    // painting, the compositor's pieces converted on the GPU, a painter prepared in the background), which Vulkan leaves to
    // the caller to keep apart.
    VkResult Submit(const VkSubmitInfo2& submit, VkFence fence) const;
    // vkQueuePresentKHR and vkQueueWaitIdle, under the same lock.
    VkResult Present(const VkPresentInfoKHR& present) const;
    VkResult WaitIdle() const;
    uint32_t QueueFamily() const;
    uint32_t ApiVersion() const;  // the physical device's
    bool HasLocalRead() const;
    // Whether the device is gone (its driver was replaced or reset, the adapter removed): nothing drawn on it comes back, and Shared makes another.
    bool Lost() const;
    std::string Name() const;
    // The memory type for a requirement's bits with the wanted properties; with !required, any of the bits when none has
    // them. UINT32_MAX when there is none.
    uint32_t MemoryType(uint32_t bits, VkMemoryPropertyFlags want, bool required) const;

    // The pipeline cache every pipeline on this device is made with (PipelineCache.h): made at creation from the file at
    // PipelineCachePath() when that file fits this device and driver, empty otherwise, and written back to the file when the
    // device is destroyed and, after pipelines were made, half a second after the last one (RequestPipelineCacheSave), so a
    // process that ends without destroying the device keeps them. A write happens only when the data changed.
    VkPipelineCache PipelineCache() const;
    PipelineCacheIdentity CacheIdentity() const;
    std::size_t PipelineCacheLoadedBytes() const; // the bytes taken from the file at creation, 0 when none were
    // Writes the cache's data to its file now, when it changed since it was read or last written; from any thread. False and
    // *error when the write fails; true with nothing written when there is no file path.
    bool SavePipelineCache(std::string* error = nullptr);
    // Asks for the write half a second from now on a thread of the device's, each call moving it later; from any thread.
    void RequestPipelineCacheSave();

#ifdef _WIN32
    IDXGIFactory2* Factory() const;
    IDXGIAdapter1* Adapter() const;
    ID3D11Device5* D3D11() const;
    ID3D11DeviceContext4* D3D11Context() const;
    // A second D3D11 device on the same adapter, made when it is first asked for, for work that waits in the system: a wait holds its
    // device's lock, and every other call on that device with it. Null with *error; asked for from one thread.
    ID3D11Device5* WaitingD3D11(std::string* error) const;
#endif

private:
    GpuDevice();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Messages seen by the Vulkan validation layer in this process. The layer is enabled only when the environment variable
// GLASSIER_VULKAN_VALIDATION is set to 1 before a GpuDevice is created.
struct ValidationCounts {
    int errors{}, warnings{};
};
ValidationCounts GetValidationCounts();

} // namespace Glassier::Platform
