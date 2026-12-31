#include <Glassier/Window/Presenter.h>
#include <Glassier/Render/GpuDevice.h>

#include <windows.h>
#include <d3d11_4.h>
#include <dcomp.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include <volk.h>

// IID_PPV_ARGS expands to __uuidof, a Microsoft extension token that -Wpedantic flags.
#pragma clang diagnostic ignored "-Wlanguage-extension-token"

#include "Material/ImageOps.h"
#include <Glassier/Runtime/Timing.h>

namespace Glassier::Platform {

namespace {

using Microsoft::WRL::ComPtr;

// The format of the shared image, the back buffers and the staging data (proven in the DCompAlpha
// spike: FP16 scRGB blends exactly, an 8-bit surface does not).
constexpr DXGI_FORMAT kDxgiFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr VkFormat kVkFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkDeviceSize kBytesPerPixel = 8;

//@own: zero-initialised Vulkan structure with its sType and pNext
template <class T>
T Init(VkStructureType type, const void* next = nullptr) {
    T value{};
    value.sType = type;
    value.pNext = const_cast<void*>(next);
    return value;
}

//@own: error text naming the failing call and its HRESULT
bool FailHr(std::string& error, const char* call, HRESULT hr) {
    char text[160];
    std::snprintf(text, sizeof(text), "%s failed: HRESULT 0x%08lX", call, static_cast<unsigned long>(hr));
    error = text;
    return false;
}

//@own: error text naming the failing call and its VkResult
bool FailVk(std::string& error, const char* call, VkResult result) {
    char text[160];
    std::snprintf(text, sizeof(text), "%s failed: VkResult %d", call, static_cast<int>(result));
    error = text;
    return false;
}

//@own: error text for a failure that has no result code
bool FailText(std::string& error, const char* what) {
    error = what;
    return false;
}

#define GLASSIER_HR(expr, call)                         \
    do {                                                \
        const HRESULT hr_ = (expr);                     \
        if (FAILED(hr_)) return FailHr(error, call, hr_); \
    } while (0)
#define GLASSIER_VK(expr, call)                          \
    do {                                                 \
        const VkResult r_ = (expr);                      \
        if (r_ != VK_SUCCESS) return FailVk(error, call, r_); \
    } while (0)

} // namespace

struct Presenter::Impl {
    std::shared_ptr<GpuDevice> gpu;  // first, so it is released last
    HWND hwnd = nullptr;
    UINT width = 0, height = 0;                 // the size of the frames Present takes
    UINT capacityWidth = 0, capacityHeight = 0; // the size of the swapchain buffers, the shared image and the staging buffer; never below the frame size
    UINT reservedWidth = 0, reservedHeight = 0; // a size the buffers are kept at least as large as, while frames of many sizes follow (0: none)

    ComPtr<IDXGIFactory2> factory;
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D11Device5> d3d;
    ComPtr<ID3D11DeviceContext4> context;
    ComPtr<IDXGISwapChain2> swapchain;
    HANDLE latency = nullptr;
    bool latencyTaken = false; // an Upload has taken the latency waitable's count and no Flip has returned it yet
    ComPtr<IDCompositionDevice> dcomp;
    ComPtr<IDCompositionTarget> target;
    ComPtr<IDCompositionVisual> visual;
    ComPtr<ID3D11Fence> fence;
    UINT64 fenceValue = 0;
    HANDLE fenceEvent = nullptr;

    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    uint32_t family = 0;
    VkQueue queue = VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandBuffer commands = VK_NULL_HANDLE;
    VkFence cpuFence = VK_NULL_HANDLE;
    VkSemaphore timeline = VK_NULL_HANDLE;

    ComPtr<ID3D11Texture2D> sharedTexture;
    VkImage sharedImage = VK_NULL_HANDLE;
    VkDeviceMemory sharedMemory = VK_NULL_HANDLE;

    VkBuffer staging = VK_NULL_HANDLE;
    VkDeviceMemory stagingMemory = VK_NULL_HANDLE;
    void* stagingMapped = nullptr;

    ~Impl();
    bool CreateD3D(std::string& error);
    bool CreateVulkan(std::string& error);
    bool CreateSharedFence(std::string& error);
    bool CreateSharedImage(std::string& error);
    bool CreateStaging(std::string& error);
    void DestroySharedImage();
    void DestroyStaging();
    void WaitIdle();
    bool Resize(UINT w, UINT h, std::string& error);
    bool Reserve(UINT w, UINT h, std::string& error);
    bool Regrow(UINT capacityW, UINT capacityH, std::string& error);
    bool RecordCopy(std::string& error);
    bool Upload(const Image& frame, std::string& error);
    bool Flip(std::string& error);
};

//@own: release of every device object
Presenter::Impl::~Impl() {
    if (device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device);
    }
    if (context && fence) {
        WaitIdle();
    }
    DestroyStaging();
    DestroySharedImage();
    if (device != VK_NULL_HANDLE) {
        if (timeline != VK_NULL_HANDLE) vkDestroySemaphore(device, timeline, nullptr);
        if (cpuFence != VK_NULL_HANDLE) vkDestroyFence(device, cpuFence, nullptr);
        if (pool != VK_NULL_HANDLE) vkDestroyCommandPool(device, pool, nullptr);
    }
    visual.Reset();
    target.Reset();
    dcomp.Reset();
    if (latency != nullptr) CloseHandle(latency);
    if (fenceEvent != nullptr) CloseHandle(fenceEvent);
}

// The GPU device of the window's monitor, the composition swapchain, DirectComposition.
//@own: composition swapchain and DirectComposition visual on the window's GPU device (DCompAlpha spike)
bool Presenter::Impl::CreateD3D(std::string& error) {
    std::string message;
    gpu = GpuDevice::Create(hwnd, &message);
    if (!gpu) return FailText(error, message.c_str());
    factory = gpu->Factory();
    adapter = gpu->Adapter();
    d3d = gpu->D3D11();
    context = gpu->D3D11Context();

    DXGI_SWAP_CHAIN_DESC1 description{};
    description.Width = capacityWidth;
    description.Height = capacityHeight;
    description.Format = kDxgiFormat;
    description.SampleDesc = {1, 0};
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.BufferCount = 2;
    description.Scaling = DXGI_SCALING_STRETCH;
    description.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    description.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
    description.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    ComPtr<IDXGISwapChain1> swapchain1;
    GLASSIER_HR(factory->CreateSwapChainForComposition(d3d.Get(), &description, nullptr, &swapchain1),
                "IDXGIFactory2::CreateSwapChainForComposition");
    GLASSIER_HR(swapchain1.As(&swapchain), "IDXGISwapChain1::QueryInterface(IDXGISwapChain2)");
    GLASSIER_HR(swapchain->SetMaximumFrameLatency(1), "IDXGISwapChain2::SetMaximumFrameLatency");
    ComPtr<IDXGISwapChain3> swapchain3;
    GLASSIER_HR(swapchain.As(&swapchain3), "IDXGISwapChain2::QueryInterface(IDXGISwapChain3)");
    GLASSIER_HR(swapchain3->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G10_NONE_P709), "IDXGISwapChain3::SetColorSpace1(scRGB)");
    latency = swapchain->GetFrameLatencyWaitableObject();
    if (latency == nullptr) return FailText(error, "IDXGISwapChain2::GetFrameLatencyWaitableObject returned no handle");

    ComPtr<IDXGIDevice> dxgiDevice;
    GLASSIER_HR(d3d.As(&dxgiDevice), "ID3D11Device::QueryInterface(IDXGIDevice)");
    GLASSIER_HR(DCompositionCreateDevice(dxgiDevice.Get(), IID_PPV_ARGS(&dcomp)), "DCompositionCreateDevice");
    GLASSIER_HR(dcomp->CreateTargetForHwnd(hwnd, TRUE, &target), "IDCompositionDevice::CreateTargetForHwnd");
    GLASSIER_HR(dcomp->CreateVisual(&visual), "IDCompositionDevice::CreateVisual");
    GLASSIER_HR(visual->SetContent(swapchain.Get()), "IDCompositionVisual::SetContent");
    GLASSIER_HR(target->SetRoot(visual.Get()), "IDCompositionTarget::SetRoot");
    GLASSIER_HR(dcomp->Commit(), "IDCompositionDevice::Commit");
    return true;
}

// The GPU device's Vulkan side, and the command buffer the uploads are recorded in.
//@own: command pool, command buffer and fence of the presenter on the GPU device's queue
bool Presenter::Impl::CreateVulkan(std::string& error) {
    physical = gpu->Physical();
    device = gpu->Device();
    family = gpu->QueueFamily();
    queue = gpu->Queue();
    VkCommandPoolCreateInfo poolInfo = Init<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = family;
    GLASSIER_VK(vkCreateCommandPool(device, &poolInfo, nullptr, &pool), "vkCreateCommandPool");
    VkCommandBufferAllocateInfo allocateInfo = Init<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    allocateInfo.commandPool = pool;
    allocateInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocateInfo.commandBufferCount = 1;
    GLASSIER_VK(vkAllocateCommandBuffers(device, &allocateInfo, &commands), "vkAllocateCommandBuffers");
    VkFenceCreateInfo fenceInfo = Init<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    GLASSIER_VK(vkCreateFence(device, &fenceInfo, nullptr, &cpuFence), "vkCreateFence");
    return true;
}

// One D3D11 fence, shared as an NT handle and imported into Vulkan as a timeline semaphore.
//@own: shared ID3D11Fence imported as a Vulkan timeline semaphore (DCompAlpha spike)
bool Presenter::Impl::CreateSharedFence(std::string& error) {
    VkSemaphoreTypeCreateInfo type = Init<VkSemaphoreTypeCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO);
    type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    VkPhysicalDeviceExternalSemaphoreInfo info = Init<VkPhysicalDeviceExternalSemaphoreInfo>(VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_SEMAPHORE_INFO, &type);
    info.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D11_FENCE_BIT;
    VkExternalSemaphoreProperties properties = Init<VkExternalSemaphoreProperties>(VK_STRUCTURE_TYPE_EXTERNAL_SEMAPHORE_PROPERTIES);
    vkGetPhysicalDeviceExternalSemaphoreProperties(physical, &info, &properties);
    if (!(properties.externalSemaphoreFeatures & VK_EXTERNAL_SEMAPHORE_FEATURE_IMPORTABLE_BIT)) {
        return FailText(error, "the Vulkan device cannot import a D3D11 fence as a timeline semaphore");
    }

    GLASSIER_HR(d3d->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&fence)), "ID3D11Device5::CreateFence(D3D11_FENCE_FLAG_SHARED)");
    HANDLE handle = nullptr;
    GLASSIER_HR(fence->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &handle), "ID3D11Fence::CreateSharedHandle");

    VkSemaphoreCreateInfo semaphoreInfo = Init<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &type);
    VkResult result = vkCreateSemaphore(device, &semaphoreInfo, nullptr, &timeline);
    if (result != VK_SUCCESS) {
        CloseHandle(handle);
        return FailVk(error, "vkCreateSemaphore(timeline)", result);
    }
    VkImportSemaphoreWin32HandleInfoKHR import = Init<VkImportSemaphoreWin32HandleInfoKHR>(VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_WIN32_HANDLE_INFO_KHR);
    import.semaphore = timeline;
    import.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D11_FENCE_BIT;
    import.handle = handle;
    const auto importSemaphore = reinterpret_cast<PFN_vkImportSemaphoreWin32HandleKHR>(vkGetDeviceProcAddr(device, "vkImportSemaphoreWin32HandleKHR"));
    result = importSemaphore != nullptr ? importSemaphore(device, &import) : VK_ERROR_EXTENSION_NOT_PRESENT;
    CloseHandle(handle); // importing an NT handle does not transfer its ownership
    if (result != VK_SUCCESS) return FailVk(error, "vkImportSemaphoreWin32HandleKHR(D3D11_FENCE)", result);
    fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (fenceEvent == nullptr) return FailText(error, "CreateEventW failed");
    return true;
}

//@own: release of the shared image and its Vulkan import
void Presenter::Impl::DestroySharedImage() {
    if (sharedImage != VK_NULL_HANDLE) vkDestroyImage(device, sharedImage, nullptr);
    if (sharedMemory != VK_NULL_HANDLE) vkFreeMemory(device, sharedMemory, nullptr);
    sharedImage = VK_NULL_HANDLE;
    sharedMemory = VK_NULL_HANDLE;
    sharedTexture.Reset();
}

// D3D11 allocates the texture; Vulkan imports it as VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT
// with a dedicated allocation. Vulkan never exports (OPAQUE_WIN32 fails on this driver).
//@own: D3D11 shared image imported into Vulkan (DCompAlpha spike)
bool Presenter::Impl::CreateSharedImage(std::string& error) {
    D3D11_TEXTURE2D_DESC description{};
    description.Width = capacityWidth;
    description.Height = capacityHeight;
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = kDxgiFormat;
    description.SampleDesc = {1, 0};
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    description.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
    GLASSIER_HR(d3d->CreateTexture2D(&description, nullptr, &sharedTexture), "ID3D11Device::CreateTexture2D(SHARED | SHARED_NTHANDLE)");
    ComPtr<IDXGIResource1> resource;
    GLASSIER_HR(sharedTexture.As(&resource), "ID3D11Texture2D::QueryInterface(IDXGIResource1)");
    HANDLE handle = nullptr;
    GLASSIER_HR(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, &handle),
                "IDXGIResource1::CreateSharedHandle");

    const auto type = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT;
    VkExternalMemoryImageCreateInfo external = Init<VkExternalMemoryImageCreateInfo>(VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO);
    external.handleTypes = type;
    VkImageCreateInfo imageInfo = Init<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, &external);
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = kVkFormat;
    imageInfo.extent = {capacityWidth, capacityHeight, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkResult result = vkCreateImage(device, &imageInfo, nullptr, &sharedImage);
    if (result != VK_SUCCESS) {
        CloseHandle(handle);
        return FailVk(error, "vkCreateImage(D3D11_TEXTURE)", result);
    }
    VkMemoryWin32HandlePropertiesKHR handleProperties = Init<VkMemoryWin32HandlePropertiesKHR>(VK_STRUCTURE_TYPE_MEMORY_WIN32_HANDLE_PROPERTIES_KHR);
    const auto getHandleProperties = reinterpret_cast<PFN_vkGetMemoryWin32HandlePropertiesKHR>(vkGetDeviceProcAddr(device, "vkGetMemoryWin32HandlePropertiesKHR"));
    result = getHandleProperties != nullptr ? getHandleProperties(device, type, handle, &handleProperties) : VK_ERROR_EXTENSION_NOT_PRESENT;
    if (result != VK_SUCCESS) {
        CloseHandle(handle);
        return FailVk(error, "vkGetMemoryWin32HandlePropertiesKHR(D3D11_TEXTURE)", result);
    }
    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(device, sharedImage, &requirements);
    const uint32_t bits = requirements.memoryTypeBits & handleProperties.memoryTypeBits;
    const uint32_t index = gpu->MemoryType(bits ? bits : handleProperties.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, false);
    if (index == UINT32_MAX) {
        CloseHandle(handle);
        return FailText(error, "no Vulkan memory type fits the imported D3D11 texture");
    }
    VkMemoryDedicatedAllocateInfo dedicated = Init<VkMemoryDedicatedAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO);
    dedicated.image = sharedImage;
    VkImportMemoryWin32HandleInfoKHR import = Init<VkImportMemoryWin32HandleInfoKHR>(VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR, &dedicated);
    import.handleType = type;
    import.handle = handle;
    VkMemoryAllocateInfo allocateInfo = Init<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &import);
    allocateInfo.allocationSize = requirements.size;
    allocateInfo.memoryTypeIndex = index;
    result = vkAllocateMemory(device, &allocateInfo, nullptr, &sharedMemory);
    CloseHandle(handle); // importing an NT handle does not transfer its ownership
    if (result != VK_SUCCESS) return FailVk(error, "vkAllocateMemory(import D3D11_TEXTURE)", result);
    GLASSIER_VK(vkBindImageMemory(device, sharedImage, sharedMemory, 0), "vkBindImageMemory");
    return true;
}

//@own: release of the host-visible staging buffer
void Presenter::Impl::DestroyStaging() {
    if (stagingMapped != nullptr) vkUnmapMemory(device, stagingMemory);
    if (staging != VK_NULL_HANDLE) vkDestroyBuffer(device, staging, nullptr);
    if (stagingMemory != VK_NULL_HANDLE) vkFreeMemory(device, stagingMemory, nullptr);
    stagingMapped = nullptr;
    staging = VK_NULL_HANDLE;
    stagingMemory = VK_NULL_HANDLE;
}

//@own: host-visible staging buffer holding one frame of half floats
bool Presenter::Impl::CreateStaging(std::string& error) {
    VkBufferCreateInfo bufferInfo = Init<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    bufferInfo.size = static_cast<VkDeviceSize>(capacityWidth) * capacityHeight * kBytesPerPixel;
    bufferInfo.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    GLASSIER_VK(vkCreateBuffer(device, &bufferInfo, nullptr, &staging), "vkCreateBuffer(staging)");
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(device, staging, &requirements);
    const uint32_t index = gpu->MemoryType(requirements.memoryTypeBits,
                                          VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, true);
    if (index == UINT32_MAX) return FailText(error, "no host-visible, host-coherent Vulkan memory type for the staging buffer");
    VkMemoryAllocateInfo allocateInfo = Init<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    allocateInfo.allocationSize = requirements.size;
    allocateInfo.memoryTypeIndex = index;
    GLASSIER_VK(vkAllocateMemory(device, &allocateInfo, nullptr, &stagingMemory), "vkAllocateMemory(staging)");
    GLASSIER_VK(vkBindBufferMemory(device, staging, stagingMemory, 0), "vkBindBufferMemory(staging)");
    GLASSIER_VK(vkMapMemory(device, stagingMemory, 0, VK_WHOLE_SIZE, 0, &stagingMapped), "vkMapMemory(staging)");
    return true;
}

// The one place that waits for idle: before the buffers and the shared image are replaced.
//@own: wait for both APIs to finish before a resize or teardown
void Presenter::Impl::WaitIdle() {
    if (queue != VK_NULL_HANDLE) vkQueueWaitIdle(queue);
    if (fence && fenceEvent != nullptr && SUCCEEDED(fence->SetEventOnCompletion(fenceValue, fenceEvent))) {
        context->Flush();
        WaitForSingleObject(fenceEvent, 5000);
    }
}

// The buffers have a capacity of at least the frame size. DirectComposition shows a buffer larger
// than its window top-left aligned, unscaled and clipped to the window (a capture of the window
// after resizes checks it: GlassierDemo --capture-check), so a size that fits the capacity, and is
// not far below it, changes only the size of the frames and the copy extents. Otherwise the buffers
// are re-created with a quarter of slack rounded up to 64 pixels.
//@own: swapchain resize that keeps the buffers while the new size fits them
bool Presenter::Impl::Resize(UINT w, UINT h, std::string& error) {
    Timing::Scope timingResize("present.resize");
    // While a size is reserved the buffers only have to hold the frame: they are as large as the reserve and stay so.
    const bool fits = w <= capacityWidth && h <= capacityHeight &&
                      (reservedWidth != 0 || static_cast<std::uint64_t>(capacityWidth) * capacityHeight <= 4ull * w * h);
    if (!fits) {
        const auto withSlack = [](UINT extent) { return (extent + extent / 4 + 63) / 64 * 64; };
        width = w;
        height = h;
        if (!Regrow(withSlack(w), withSlack(h), error)) return false;
    }
    width = w;
    height = h;
    return true;
}

// The buffers are re-created at a capacity; `width` and `height` are the frame size they are for.
//@own: swapchain buffers, shared image and staging buffer re-created at a capacity
bool Presenter::Impl::Regrow(UINT capacityW, UINT capacityH, std::string& error) {
    WaitIdle();
    DestroyStaging();
    DestroySharedImage();
    context->ClearState();
    context->Flush();
    capacityWidth = capacityW;
    capacityHeight = capacityH;
    GLASSIER_HR(swapchain->ResizeBuffers(2, capacityWidth, capacityHeight, kDxgiFormat, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT),
                "IDXGISwapChain::ResizeBuffers");
    return CreateSharedImage(error) && CreateStaging(error);
}

// A caller that is about to show frames of many sizes up to (w, h) takes the growth at once, where it is not on the clock of a
// frame, instead of one buffer re-creation after another as the sizes pass the capacity. (0, 0) lifts the reserve.
//@own: buffers kept at least as large as a reserved size
bool Presenter::Impl::Reserve(UINT w, UINT h, std::string& error) {
    reservedWidth = w;
    reservedHeight = h;
    if (w == 0 || h == 0 || (w <= capacityWidth && h <= capacityHeight)) return true;
    return Regrow(std::max(capacityWidth, w), std::max(capacityHeight, h), error);
}


// Copy staging to the shared image between the external acquire and release.
//@own: command buffer copying the staging buffer into the shared image (DCompAlpha spike barriers)
bool Presenter::Impl::RecordCopy(std::string& error) {
    VkCommandBufferBeginInfo beginInfo = Init<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    GLASSIER_VK(vkBeginCommandBuffer(commands, &beginInfo), "vkBeginCommandBuffer");

    // Acquire from the external owner (D3D11). Every pixel is rewritten: the old content is discarded.
    VkImageMemoryBarrier2 acquire = Init<VkImageMemoryBarrier2>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2);
    acquire.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
    acquire.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    acquire.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    acquire.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    acquire.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    acquire.srcQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
    acquire.dstQueueFamilyIndex = family;
    acquire.image = sharedImage;
    acquire.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo dependency = Init<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &acquire;
    vkCmdPipelineBarrier2(commands, &dependency);

    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {width, height, 1};
    vkCmdCopyBufferToImage(commands, staging, sharedImage, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);

    // Release to the external owner.
    VkImageMemoryBarrier2 release = acquire;
    release.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
    release.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    release.dstStageMask = VK_PIPELINE_STAGE_2_NONE;
    release.dstAccessMask = VK_ACCESS_2_NONE;
    release.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    release.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    release.srcQueueFamilyIndex = family;
    release.dstQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
    dependency.pImageMemoryBarriers = &release;
    vkCmdPipelineBarrier2(commands, &dependency);
    GLASSIER_VK(vkEndCommandBuffer(commands), "vkEndCommandBuffer");
    return true;
}

// Blocks on the frame-latency waitable, copies the frame into the shared image, then D3D11 waits on
// the fence, copies onto the back buffer, signals and presents.
//@own: a frame copied onto the swapchain's back buffer through the shared image and fence (DCompAlpha spike), not yet shown
bool Presenter::Impl::Upload(const Image& frame, std::string& error) {
    if (frame.width != static_cast<int>(width) || frame.height != static_cast<int>(height)) {
        return FailText(error, "Present: the frame size differs from the presenter's size");
    }
    Timing::Scope timingTotal("present.total");
    // The waitable is a semaphore: a wait takes its count and only a retired Present gives it back. An Upload that is
    // followed by another Upload (the frame was dropped, or the size changed again before the flip) must not wait a
    // second time, which would block for the whole timeout with no Present on its way to return the count.
    if (!latencyTaken) {
        Timing::BlockedScope timing("present.latencyWait");
        WaitForSingleObjectEx(latency, 1000, TRUE);
        latencyTaken = true;
    }
    {
        Timing::Scope timing("present.fenceWait");
        GLASSIER_VK(vkWaitForFences(device, 1, &cpuFence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
    }
    GLASSIER_VK(vkResetFences(device, 1, &cpuFence), "vkResetFences");
    GLASSIER_VK(vkResetCommandBuffer(commands, 0), "vkResetCommandBuffer");

    {
        Timing::Scope timing("present.convert");
        ToHalfFloatLinearPremultiplied(frame, static_cast<std::uint16_t*>(stagingMapped));
    }
    {
        Timing::Scope timingUpload("present.upload");
        if (!RecordCopy(error)) return false;

        // Vulkan waits until D3D11 has finished copying the previous frame, then signals render done.
        const UINT64 copied = fenceValue, rendered = fenceValue + 1;
        VkSemaphoreSubmitInfo wait = Init<VkSemaphoreSubmitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO);
        wait.semaphore = timeline;
        wait.value = copied;
        wait.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        VkSemaphoreSubmitInfo signal = wait;
        signal.value = rendered;
        VkCommandBufferSubmitInfo commandInfo = Init<VkCommandBufferSubmitInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO);
        commandInfo.commandBuffer = commands;
        VkSubmitInfo2 submit = Init<VkSubmitInfo2>(VK_STRUCTURE_TYPE_SUBMIT_INFO_2);
        submit.waitSemaphoreInfoCount = 1;
        submit.pWaitSemaphoreInfos = &wait;
        submit.commandBufferInfoCount = 1;
        submit.pCommandBufferInfos = &commandInfo;
        submit.signalSemaphoreInfoCount = 1;
        submit.pSignalSemaphoreInfos = &signal;
        GLASSIER_VK(gpu->Submit(submit, cpuFence), "vkQueueSubmit2");

        GLASSIER_HR(context->Wait(fence.Get(), rendered), "ID3D11DeviceContext4::Wait");
        ComPtr<ID3D11Texture2D> back;
        GLASSIER_HR(swapchain->GetBuffer(0, IID_PPV_ARGS(&back)), "IDXGISwapChain::GetBuffer");
        if ((width != capacityWidth || height != capacityHeight)) {
            // The buffer is larger than the frame and a flip-model buffer keeps what an earlier frame left in it: what the
            // window shows beyond the frame is transparent, never a stale area.
            ComPtr<ID3D11RenderTargetView> view;
            GLASSIER_HR(d3d->CreateRenderTargetView(back.Get(), nullptr, &view), "ID3D11Device::CreateRenderTargetView(back buffer)");
            const float transparent[4] = {0.0f, 0.0f, 0.0f, 0.0f};
            context->ClearRenderTargetView(view.Get(), transparent);
        }
        const D3D11_BOX box{0, 0, 0, width, height, 1};
        context->CopySubresourceRegion(back.Get(), 0, 0, 0, 0, sharedTexture.Get(), 0, &box);
        GLASSIER_HR(context->Signal(fence.Get(), rendered + 1), "ID3D11DeviceContext4::Signal");
        fenceValue = rendered + 1;
        // Flip may come much later than Upload (and another Upload may come first): the signal the next Vulkan submit waits
        // for must not sit in the D3D11 command queue until a Present flushes it.
        context->Flush();
    }
    return true;
}

// Queues the uploaded frame for the next vertical blank.
//@own: swapchain present of the frame Upload copied
bool Presenter::Impl::Flip(std::string& error) {
    Timing::Scope timingSwap("present.swapchain");
    const HRESULT hr = swapchain->Present(1, 0);
    if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
        char call[96];
        std::snprintf(call, sizeof(call), "IDXGISwapChain::Present (device removed reason 0x%08lX)",
                      static_cast<unsigned long>(d3d->GetDeviceRemovedReason()));
        return FailHr(error, call, hr);
    }
    GLASSIER_HR(hr, "IDXGISwapChain::Present");
    latencyTaken = false;
    return true;
}

//@own: private constructor of the presenter
Presenter::Presenter() : impl_(std::make_unique<Impl>()) {}

//@own: destructor defined where Impl is complete
Presenter::~Presenter() = default;

//@own: presenter creation, no Apple counterpart
std::unique_ptr<Presenter> Presenter::Create(NativeWindow hwnd, int widthPx, int heightPx, std::string* error) {
    std::string message;
    if (hwnd == nullptr || widthPx <= 0 || heightPx <= 0) {
        if (error != nullptr) *error = "Presenter::Create: window or size is invalid";
        return nullptr;
    }
    std::unique_ptr<Presenter> presenter(new Presenter());
    Impl& impl = *presenter->impl_;
    impl.hwnd = static_cast<HWND>(hwnd);
    impl.width = static_cast<UINT>(widthPx);
    impl.height = static_cast<UINT>(heightPx);
    impl.capacityWidth = impl.width;
    impl.capacityHeight = impl.height;
    const bool ok = impl.CreateD3D(message) && impl.CreateVulkan(message) && impl.CreateSharedFence(message) &&
                    impl.CreateSharedImage(message) && impl.CreateStaging(message);
    if (!ok) {
        if (error != nullptr) *error = message;
        return nullptr;
    }
    return presenter;
}

//@own: presenter resize, no Apple counterpart
bool Presenter::Resize(int widthPx, int heightPx, std::string* error) {
    std::string message;
    if (widthPx <= 0 || heightPx <= 0) {
        if (error != nullptr) *error = "Presenter::Resize: invalid size";
        return false;
    }
    const bool ok = impl_->Resize(static_cast<UINT>(widthPx), static_cast<UINT>(heightPx), message);
    if (!ok && error != nullptr) *error = message;
    return ok;
}

//@own: presenter reserve, no Apple counterpart
bool Presenter::Reserve(int widthPx, int heightPx, std::string* error) {
    std::string message;
    const bool ok = impl_->Reserve(static_cast<UINT>(std::max(widthPx, 0)), static_cast<UINT>(std::max(heightPx, 0)), message);
    if (!ok && error != nullptr) *error = message;
    return ok;
}

//@own: presenter frame submission, no Apple counterpart
bool Presenter::Present(const Image& frame, std::string* error) {
    std::string message;
    const bool ok = impl_->Upload(frame, message) && impl_->Flip(message);
    if (!ok && error != nullptr) *error = message;
    return ok;
}

//@own: presenter upload of a frame onto the back buffer, no Apple counterpart
bool Presenter::Upload(const Image& frame, std::string* error) {
    std::string message;
    const bool ok = impl_->Upload(frame, message);
    if (!ok && error != nullptr) *error = message;
    return ok;
}

//@own: presenter flip of the uploaded frame, no Apple counterpart
bool Presenter::Flip(std::string* error) {
    std::string message;
    const bool ok = impl_->Flip(message);
    if (!ok && error != nullptr) *error = message;
    return ok;
}

//@own: CPU-side conversion to the staging layout
std::vector<std::uint16_t> StagingFromImage(const Image& frame) {
    std::vector<std::uint16_t> staging(frame.rgba.size());
    ToHalfFloatLinearPremultiplied(frame, staging.data());
    return staging;
}

//@own: the conversion of the pixels that changed (each is converted alone by the same function, so the rows' spans give StagingFromImage's bits)
void RestageChangedPixels(const Image& before, const Image& now, std::vector<std::uint16_t>& staging) {
    const std::size_t width = static_cast<std::size_t>(now.width);
    Image span;
    span.height = 1;
    for (std::size_t y = 0; y < static_cast<std::size_t>(now.height); ++y) {
        const float* row = now.rgba.data() + 4 * width * y;
        const float* old = before.rgba.data() + 4 * width * y;
        std::size_t first = 0, last = width;
        while (first < width && std::memcmp(row + 4 * first, old + 4 * first, 4 * sizeof(float)) == 0) ++first;
        if (first == width) continue;
        while (last > first && std::memcmp(row + 4 * (last - 1), old + 4 * (last - 1), 4 * sizeof(float)) == 0) --last;
        span.width = static_cast<int>(last - first);
        span.rgba.assign(row + 4 * first, row + 4 * last);
        ToHalfFloatLinearPremultiplied(span, staging.data() + 4 * (width * y + first));
    }
}

} // namespace Glassier::Platform
