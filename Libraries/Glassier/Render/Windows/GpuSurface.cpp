#include <Glassier/Render/GpuSurface.h>
#include <Glassier/Render/DrawRecords.h>

#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstdio>

// IID_PPV_ARGS expands to __uuidof, a Microsoft extension token that -Wpedantic flags.
#pragma clang diagnostic ignored "-Wlanguage-extension-token"

namespace Glassier::Platform {

namespace {

using Microsoft::WRL::ComPtr;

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

#define GLASSIER_HR(expr, call)                           \
    do {                                                  \
        const HRESULT hr_ = (expr);                       \
        if (FAILED(hr_)) return FailHr(error, call, hr_); \
    } while (0)
#define GLASSIER_VK(expr, call)                               \
    do {                                                      \
        const VkResult r_ = (expr);                           \
        if (r_ != VK_SUCCESS) return FailVk(error, call, r_); \
    } while (0)

// The format of every piece and of the Presenter's swapchain: linear premultiplied half floats.
constexpr DXGI_FORMAT kDxgiFormats[] = {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM};
constexpr VkFormat kVkFormats[] = {VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_A2B10G10R10_UNORM_PACK32};

} // namespace

struct GpuSurface::Impl {
    std::shared_ptr<GpuDevice> gpu;  // first, so it is released last
    ComPtr<ID3D11Device5> d3d;
    ComPtr<ID3D11DeviceContext4> context;
    int width = 0, height = 0;
    Kind kind = Kind::Piece;
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11Fence> fence;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkSemaphore timeline = VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE;
    // The command buffers of the renders, taken in turn: one is recorded again once its own commands are done, so a render waits on the
    // CPU only for the one kSlots before it. The image's use is ordered on the GPU, by the timeline.
    struct Slot {
        VkCommandBuffer commands = VK_NULL_HANDLE;
        VkFence done = VK_NULL_HANDLE;
    };
    static constexpr std::size_t kSlots = 6;
    Slot slots[kSlots];
    std::size_t nextSlot = 0;
    // The fence's last value: odd after a Render (Vulkan's work), even after a copy (D3D11's). Render waits for the last one,
    // whoever signalled it, so neither side touches the image while the other is using it.
    uint64_t value = 0;
    uint64_t rendered = 0;  // the value the last Render signals
    bool initialized = false;  // the image has left VK_IMAGE_LAYOUT_UNDEFINED

    ~Impl();
    bool Create(std::string& error);
};

//@own: release of the image, its memory, the semaphore and the command objects
GpuSurface::Impl::~Impl() {
    const VkDevice device = gpu ? gpu->Device() : VK_NULL_HANDLE;
    if (device == VK_NULL_HANDLE) return;
    for (const Slot& slot : slots) {
        if (slot.done == VK_NULL_HANDLE) continue;
        vkWaitForFences(device, 1, &slot.done, VK_TRUE, UINT64_MAX);
        vkDestroyFence(device, slot.done, nullptr);
    }
    if (pool != VK_NULL_HANDLE) vkDestroyCommandPool(device, pool, nullptr);
    if (timeline != VK_NULL_HANDLE) vkDestroySemaphore(device, timeline, nullptr);
    if (image != VK_NULL_HANDLE) vkDestroyImage(device, image, nullptr);
    if (memory != VK_NULL_HANDLE) vkFreeMemory(device, memory, nullptr);
}

// D3D11 allocates the texture and the fence and shares both as NT handles; Vulkan imports the texture
// (VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT, a dedicated allocation) and the fence as a timeline semaphore, the
// Presenter's route (DCompAlpha spike).
//@own: a D3D11 shared texture and fence imported into Vulkan
bool GpuSurface::Impl::Create(std::string& error) {
    const VkDevice device = gpu->Device();

    D3D11_TEXTURE2D_DESC description{};
    description.Width = static_cast<UINT>(width);
    description.Height = static_cast<UINT>(height);
    description.MipLevels = 1;
    description.ArraySize = 1;
    description.Format = kDxgiFormats[static_cast<int>(kind)];
    description.SampleDesc = {1, 0};
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE | (kind == Kind::Piece ? D3D11_BIND_UNORDERED_ACCESS : 0u);
    description.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;
    GLASSIER_HR(d3d->CreateTexture2D(&description, nullptr, &texture), "ID3D11Device::CreateTexture2D(SHARED | SHARED_NTHANDLE)");
    ComPtr<IDXGIResource1> resource;
    GLASSIER_HR(texture.As(&resource), "ID3D11Texture2D::QueryInterface(IDXGIResource1)");
    HANDLE handle = nullptr;
    GLASSIER_HR(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, &handle),
                "IDXGIResource1::CreateSharedHandle");

    const auto type = VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT;
    VkExternalMemoryImageCreateInfo external = Init<VkExternalMemoryImageCreateInfo>(VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO);
    external.handleTypes = type;
    VkImageCreateInfo imageInfo = Init<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, &external);
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = kVkFormats[static_cast<int>(kind)];
    imageInfo.extent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                      VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT |
                      (kind == Kind::Piece ? VK_IMAGE_USAGE_STORAGE_BIT : 0u);
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkResult result = vkCreateImage(device, &imageInfo, nullptr, &image);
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
    vkGetImageMemoryRequirements(device, image, &requirements);
    const uint32_t bits = requirements.memoryTypeBits & handleProperties.memoryTypeBits;
    const uint32_t index = gpu->MemoryType(bits ? bits : handleProperties.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, false);
    if (index == UINT32_MAX) {
        CloseHandle(handle);
        error = "no Vulkan memory type fits the imported D3D11 texture";
        return false;
    }
    VkMemoryDedicatedAllocateInfo dedicated = Init<VkMemoryDedicatedAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO);
    dedicated.image = image;
    VkImportMemoryWin32HandleInfoKHR import = Init<VkImportMemoryWin32HandleInfoKHR>(VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR, &dedicated);
    import.handleType = type;
    import.handle = handle;
    VkMemoryAllocateInfo allocateInfo = Init<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &import);
    allocateInfo.allocationSize = requirements.size;
    allocateInfo.memoryTypeIndex = index;
    result = vkAllocateMemory(device, &allocateInfo, nullptr, &memory);
    CloseHandle(handle);  // importing an NT handle does not transfer its ownership
    if (result != VK_SUCCESS) return FailVk(error, "vkAllocateMemory(import D3D11_TEXTURE)", result);
    GLASSIER_VK(vkBindImageMemory(device, image, memory, 0), "vkBindImageMemory");

    VkSemaphoreTypeCreateInfo semaphoreType = Init<VkSemaphoreTypeCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO);
    semaphoreType.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    GLASSIER_HR(d3d->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&fence)), "ID3D11Device5::CreateFence(D3D11_FENCE_FLAG_SHARED)");
    HANDLE fenceHandle = nullptr;
    GLASSIER_HR(fence->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &fenceHandle), "ID3D11Fence::CreateSharedHandle");
    VkSemaphoreCreateInfo semaphoreInfo = Init<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &semaphoreType);
    result = vkCreateSemaphore(device, &semaphoreInfo, nullptr, &timeline);
    if (result != VK_SUCCESS) {
        CloseHandle(fenceHandle);
        return FailVk(error, "vkCreateSemaphore(timeline)", result);
    }
    VkImportSemaphoreWin32HandleInfoKHR importFence = Init<VkImportSemaphoreWin32HandleInfoKHR>(VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_WIN32_HANDLE_INFO_KHR);
    importFence.semaphore = timeline;
    importFence.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_D3D11_FENCE_BIT;
    importFence.handle = fenceHandle;
    const auto importSemaphore = reinterpret_cast<PFN_vkImportSemaphoreWin32HandleKHR>(vkGetDeviceProcAddr(device, "vkImportSemaphoreWin32HandleKHR"));
    result = importSemaphore != nullptr ? importSemaphore(device, &importFence) : VK_ERROR_EXTENSION_NOT_PRESENT;
    CloseHandle(fenceHandle);
    if (result != VK_SUCCESS) return FailVk(error, "vkImportSemaphoreWin32HandleKHR(D3D11_FENCE)", result);

    VkCommandPoolCreateInfo poolInfo = Init<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = gpu->QueueFamily();
    GLASSIER_VK(vkCreateCommandPool(device, &poolInfo, nullptr, &pool), "vkCreateCommandPool");
    VkCommandBufferAllocateInfo commandInfo = Init<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    commandInfo.commandPool = pool;
    commandInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    commandInfo.commandBufferCount = 1;
    VkFenceCreateInfo fenceInfo = Init<VkFenceCreateInfo>(VK_STRUCTURE_TYPE_FENCE_CREATE_INFO);
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    for (Slot& slot : slots) {
        GLASSIER_VK(vkAllocateCommandBuffers(device, &commandInfo, &slot.commands), "vkAllocateCommandBuffers");
        GLASSIER_VK(vkCreateFence(device, &fenceInfo, nullptr, &slot.done), "vkCreateFence");
    }
    return true;
}

//@own: private constructor of the surface
GpuSurface::GpuSurface() : impl_(std::make_unique<Impl>()) {}

//@own: destructor defined where Impl is complete
GpuSurface::~GpuSurface() = default;

//@own: surface creation, no Apple counterpart
std::unique_ptr<GpuSurface> GpuSurface::Create(std::shared_ptr<GpuDevice> gpu, int widthPx, int heightPx, std::string* error, Kind kind) {
    ID3D11Device5* const writer = gpu ? gpu->D3D11() : nullptr;
    return Create(std::move(gpu), writer, widthPx, heightPx, error, kind);
}

//@own: the texture and the fence on the D3D11 device given
std::unique_ptr<GpuSurface> GpuSurface::Create(std::shared_ptr<GpuDevice> gpu, ID3D11Device5* writer, int widthPx, int heightPx, std::string* error, Kind kind) {
    std::string message;
    if (!gpu || writer == nullptr || widthPx <= 0 || heightPx <= 0) {
        if (error != nullptr) *error = "GpuSurface::Create: device or size is invalid";
        return nullptr;
    }
    std::unique_ptr<GpuSurface> surface(new GpuSurface());
    surface->impl_->gpu = std::move(gpu);
    surface->impl_->d3d = writer;
    ComPtr<ID3D11DeviceContext> context;
    writer->GetImmediateContext(&context);
    if (FAILED(context.As(&surface->impl_->context))) {
        if (error != nullptr) *error = "GpuSurface::Create: the D3D11 device has no ID3D11DeviceContext4";
        return nullptr;
    }
    surface->impl_->width = widthPx;
    surface->impl_->height = heightPx;
    surface->impl_->kind = kind;
    if (!surface->impl_->Create(message)) {
        if (error != nullptr) *error = message;
        return nullptr;
    }
    return surface;
}

//@own: accessor
int GpuSurface::Width() const { return impl_->width; }
//@own: accessor
int GpuSurface::Height() const { return impl_->height; }
//@own: accessor
VkImage GpuSurface::Image() const { return impl_->image; }
//@own: accessor
VkFormat GpuSurface::Format() const { return kVkFormats[static_cast<int>(impl_->kind)]; }
//@own: accessor
uint64_t GpuSurface::Value() const { return impl_->rendered; }

// The image is acquired from D3D11 (VK_QUEUE_FAMILY_EXTERNAL) in GENERAL, its content kept (UNDEFINED only the first time),
// handed to the caller's commands, and released back to D3D11 in GENERAL; the submit waits for the fence's last value and
// signals the next.
//@own: one Vulkan render into the shared image, ordered against D3D11 by the shared fence
bool GpuSurface::Render(const std::function<void(VkCommandBuffer)>& record, std::string* message) {
    return Render(record, message, VK_NULL_HANDLE, 0);
}

//@own: one Vulkan render into the shared image, ordered against D3D11 by the shared fence, also signalling the caller's timeline semaphore when given
bool GpuSurface::Render(const std::function<void(VkCommandBuffer)>& record, std::string* message, VkSemaphore also, uint64_t alsoValue) {
    std::string error;
    auto run = [&]() -> bool {
        const VkDevice device = impl_->gpu->Device();
        Impl::Slot& slot = impl_->slots[impl_->nextSlot];
        impl_->nextSlot = (impl_->nextSlot + 1) % Impl::kSlots;
        GLASSIER_VK(vkWaitForFences(device, 1, &slot.done, VK_TRUE, UINT64_MAX), "vkWaitForFences");
        GLASSIER_VK(vkResetFences(device, 1, &slot.done), "vkResetFences");
        GLASSIER_VK(vkResetCommandBuffer(slot.commands, 0), "vkResetCommandBuffer");
        VkCommandBufferBeginInfo beginInfo = Init<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
        beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        GLASSIER_VK(vkBeginCommandBuffer(slot.commands, &beginInfo), "vkBeginCommandBuffer");

        VkImageMemoryBarrier2 acquire = Init<VkImageMemoryBarrier2>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2);
        acquire.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
        acquire.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        acquire.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        acquire.oldLayout = impl_->initialized ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED;
        acquire.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        acquire.srcQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
        acquire.dstQueueFamilyIndex = impl_->gpu->QueueFamily();
        acquire.image = impl_->image;
        acquire.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        VkDependencyInfo dependency = Init<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
        dependency.imageMemoryBarrierCount = 1;
        dependency.pImageMemoryBarriers = &acquire;
        vkCmdPipelineBarrier2(slot.commands, &dependency);

        record(slot.commands);

        VkImageMemoryBarrier2 release = acquire;
        release.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        release.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        release.dstStageMask = VK_PIPELINE_STAGE_2_NONE;
        release.dstAccessMask = VK_ACCESS_2_NONE;
        release.oldLayout = VK_IMAGE_LAYOUT_GENERAL;
        release.newLayout = VK_IMAGE_LAYOUT_GENERAL;
        release.srcQueueFamilyIndex = impl_->gpu->QueueFamily();
        release.dstQueueFamilyIndex = VK_QUEUE_FAMILY_EXTERNAL;
        dependency.pImageMemoryBarriers = &release;
        vkCmdPipelineBarrier2(slot.commands, &dependency);
        GLASSIER_VK(vkEndCommandBuffer(slot.commands), "vkEndCommandBuffer");

        VkSemaphoreSubmitInfo wait = Init<VkSemaphoreSubmitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO);
        wait.semaphore = impl_->timeline;
        wait.value = impl_->value;
        wait.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
        VkSemaphoreSubmitInfo signals[2] = {wait, wait};
        signals[0].value = impl_->value + 1;
        signals[1].semaphore = also;
        signals[1].value = alsoValue;
        VkCommandBufferSubmitInfo commandInfo = Init<VkCommandBufferSubmitInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO);
        commandInfo.commandBuffer = slot.commands;
        VkSubmitInfo2 submit = Init<VkSubmitInfo2>(VK_STRUCTURE_TYPE_SUBMIT_INFO_2);
        submit.waitSemaphoreInfoCount = 1;
        submit.pWaitSemaphoreInfos = &wait;
        submit.commandBufferInfoCount = 1;
        submit.pCommandBufferInfos = &commandInfo;
        submit.signalSemaphoreInfoCount = also != VK_NULL_HANDLE ? 2 : 1;
        submit.pSignalSemaphoreInfos = signals;
        GLASSIER_VK(impl_->gpu->Submit(submit, slot.done), "vkQueueSubmit2");
        impl_->value += 1;
        impl_->rendered = impl_->value;
        impl_->initialized = true;
        return true;
    };
    const bool ok = run();
    if (!ok && message != nullptr) *message = error;
    return ok;
}

// D3D11 waits for the last Render on the GPU, copies, and signals the next value, which the next Render waits for; the context
// is flushed so that signal does not wait in D3D11's queue for a later flush.
//@own: the shared image copied to a D3D11 texture after the last Render, ordered by the shared fence
bool GpuSurface::CopyTo(ID3D11Texture2D* destination, int x, int y, std::string* message) {
    return CopyRegionTo(destination, x, y, 0, 0, impl_->width, impl_->height, message);
}

//@own: accessor
ID3D11Texture2D* GpuSurface::Texture() const { return impl_->texture.Get(); }

//@own: all of the shared image
bool GpuSurface::CopyFrom(ID3D11Texture2D* source, int sourceX, int sourceY, std::string* message) {
    return CopyFrom(source, sourceX, sourceY, Render::Bounds{0, 0, impl_->width, impl_->height}, message);
}

//@own: D3D11's write into the shared image, ordered by the shared fence as CopyTo's read is
bool GpuSurface::CopyFrom(ID3D11Texture2D* source, int sourceX, int sourceY, const Render::Bounds& part, std::string* message) {
    std::string error;
    auto run = [&]() -> bool {
        ID3D11DeviceContext4* context = impl_->context.Get();
        GLASSIER_HR(context->Wait(impl_->fence.Get(), impl_->value), "ID3D11DeviceContext4::Wait");
        const D3D11_BOX box{static_cast<UINT>(sourceX + part.x), static_cast<UINT>(sourceY + part.y), 0, static_cast<UINT>(sourceX + part.x + part.w),
                            static_cast<UINT>(sourceY + part.y + part.h), 1};
        context->CopySubresourceRegion(impl_->texture.Get(), 0, static_cast<UINT>(part.x), static_cast<UINT>(part.y), 0, source, 0, &box);
        GLASSIER_HR(context->Signal(impl_->fence.Get(), impl_->value + 1), "ID3D11DeviceContext4::Signal");
        impl_->value += 1;
        impl_->initialized = true;
        context->Flush();
        return true;
    };
    const bool ok = run();
    if (!ok && message != nullptr) *message = error;
    return ok;
}

//@own: a rectangle of the shared image copied to a D3D11 texture after the last Render, ordered by the shared fence
bool GpuSurface::CopyRegionTo(ID3D11Texture2D* destination, int x, int y, int sourceX, int sourceY, int width, int height,
                              std::string* message) {
    std::string error;
    auto run = [&]() -> bool {
        ID3D11DeviceContext4* context = impl_->context.Get();
        GLASSIER_HR(context->Wait(impl_->fence.Get(), impl_->value), "ID3D11DeviceContext4::Wait");
        const D3D11_BOX box{static_cast<UINT>(sourceX), static_cast<UINT>(sourceY), 0, static_cast<UINT>(sourceX + width),
                            static_cast<UINT>(sourceY + height), 1};
        context->CopySubresourceRegion(destination, 0, static_cast<UINT>(x), static_cast<UINT>(y), 0, impl_->texture.Get(), 0, &box);
        GLASSIER_HR(context->Signal(impl_->fence.Get(), impl_->value + 1), "ID3D11DeviceContext4::Signal");
        impl_->value += 1;
        context->Flush();
        return true;
    };
    const bool ok = run();
    if (!ok && message != nullptr) *message = error;
    return ok;
}

} // namespace Glassier::Platform
