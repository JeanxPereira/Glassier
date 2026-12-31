#include <Glassier/Render/GpuSurface.h>

#include <cstdio>
#include <span>
#include <vector>

namespace Glassier::Platform {

namespace {

//@own: zero-initialised Vulkan structure with its sType and pNext
template <class T>
T Init(VkStructureType type, const void* next = nullptr) {
    T value{};
    value.sType = type;
    value.pNext = const_cast<void*>(next);
    return value;
}

//@own: error text naming the failing call and its VkResult
bool FailVk(std::string& error, const char* call, VkResult result) {
    char text[160];
    std::snprintf(text, sizeof(text), "%s failed: VkResult %d", call, static_cast<int>(result));
    error = text;
    return false;
}

#define GLASSIER_VK(expr, call)                               \
    do {                                                      \
        const VkResult r_ = (expr);                           \
        if (r_ != VK_SUCCESS) return FailVk(error, call, r_); \
    } while (0)

constexpr VkFormat kVkFormats[] = {VK_FORMAT_R16G16B16A16_SFLOAT, VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_A2B10G10R10_UNORM_PACK32};

//@own: a semaphore of a submit, at the whole of its commands
VkSemaphoreSubmitInfo At(VkSemaphore semaphore, std::uint64_t value) {
    VkSemaphoreSubmitInfo info = Init<VkSemaphoreSubmitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO);
    info.semaphore = semaphore;
    info.value = value;
    info.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    return info;
}

} // namespace

struct GpuSurface::Impl {
    std::shared_ptr<GpuDevice> gpu;  // first, so it is released last
    int width = 0, height = 0;
    Kind kind = Kind::Piece;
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
    static constexpr std::size_t kSlots = GpuSurface::kRendersInFlight;
    Slot slots[kSlots];
    std::size_t nextSlot = 0;
    uint64_t value = 0;        // what the last use signals
    bool initialized = false;  // the image has left VK_IMAGE_LAYOUT_UNDEFINED

    ~Impl();
    bool Create(std::string& error);
    bool Submit(const std::function<void(VkCommandBuffer)>& record, std::span<const VkSemaphoreSubmitInfo> waits, std::span<const VkSemaphoreSubmitInfo> signals,
                std::string& error);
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

//@own: an image of the device's own and the timeline its uses are ordered by
bool GpuSurface::Impl::Create(std::string& error) {
    const VkDevice device = gpu->Device();
    VkImageCreateInfo imageInfo = Init<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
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
    GLASSIER_VK(vkCreateImage(device, &imageInfo, nullptr, &image), "vkCreateImage");
    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(device, image, &requirements);
    VkMemoryAllocateInfo allocateInfo = Init<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    allocateInfo.allocationSize = requirements.size;
    allocateInfo.memoryTypeIndex = gpu->MemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, false);
    GLASSIER_VK(vkAllocateMemory(device, &allocateInfo, nullptr, &memory), "vkAllocateMemory");
    GLASSIER_VK(vkBindImageMemory(device, image, memory, 0), "vkBindImageMemory");

    VkSemaphoreTypeCreateInfo semaphoreType = Init<VkSemaphoreTypeCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO);
    semaphoreType.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    const VkSemaphoreCreateInfo semaphoreInfo = Init<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &semaphoreType);
    GLASSIER_VK(vkCreateSemaphore(device, &semaphoreInfo, nullptr, &timeline), "vkCreateSemaphore(timeline)");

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

//@own: one use of the image, after the one before it on the GPU and after `waits`, signalling the timeline's next value and `signals`
bool GpuSurface::Impl::Submit(const std::function<void(VkCommandBuffer)>& record, std::span<const VkSemaphoreSubmitInfo> waits,
                              std::span<const VkSemaphoreSubmitInfo> signals, std::string& error) {
    const VkDevice device = gpu->Device();
    Slot& slot = slots[nextSlot];
    nextSlot = (nextSlot + 1) % kSlots;
    GLASSIER_VK(vkWaitForFences(device, 1, &slot.done, VK_TRUE, UINT64_MAX), "vkWaitForFences");
    GLASSIER_VK(vkResetFences(device, 1, &slot.done), "vkResetFences");
    GLASSIER_VK(vkResetCommandBuffer(slot.commands, 0), "vkResetCommandBuffer");
    VkCommandBufferBeginInfo beginInfo = Init<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    GLASSIER_VK(vkBeginCommandBuffer(slot.commands, &beginInfo), "vkBeginCommandBuffer");
    VkImageMemoryBarrier2 barrier = Init<VkImageMemoryBarrier2>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2);
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.oldLayout = initialized ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo dependency = Init<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(slot.commands, &dependency);
    record(slot.commands);
    GLASSIER_VK(vkEndCommandBuffer(slot.commands), "vkEndCommandBuffer");

    std::vector<VkSemaphoreSubmitInfo> before(waits.begin(), waits.end()), after(signals.begin(), signals.end());
    before.push_back(At(timeline, value));
    after.push_back(At(timeline, value + 1));
    VkCommandBufferSubmitInfo commandInfo = Init<VkCommandBufferSubmitInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO);
    commandInfo.commandBuffer = slot.commands;
    VkSubmitInfo2 submit = Init<VkSubmitInfo2>(VK_STRUCTURE_TYPE_SUBMIT_INFO_2);
    submit.waitSemaphoreInfoCount = static_cast<uint32_t>(before.size());
    submit.pWaitSemaphoreInfos = before.data();
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &commandInfo;
    submit.signalSemaphoreInfoCount = static_cast<uint32_t>(after.size());
    submit.pSignalSemaphoreInfos = after.data();
    GLASSIER_VK(gpu->Submit(submit, slot.done), "vkQueueSubmit2");
    ++value;
    initialized = true;
    return true;
}

//@own: private constructor of the surface
GpuSurface::GpuSurface() : impl_(std::make_unique<Impl>()) {}

//@own: destructor defined where Impl is complete
GpuSurface::~GpuSurface() = default;

//@own: surface creation, no Apple counterpart
std::unique_ptr<GpuSurface> GpuSurface::Create(std::shared_ptr<GpuDevice> gpu, int widthPx, int heightPx, std::string* error, Kind kind) {
    if (!gpu || widthPx <= 0 || heightPx <= 0) {
        if (error != nullptr) *error = "GpuSurface::Create: device or size is invalid";
        return nullptr;
    }
    std::unique_ptr<GpuSurface> surface(new GpuSurface());
    surface->impl_->gpu = std::move(gpu);
    surface->impl_->width = widthPx;
    surface->impl_->height = heightPx;
    surface->impl_->kind = kind;
    std::string message;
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
uint64_t GpuSurface::Value() const { return impl_->value; }

//@own: one render into the image, ordered after the last by the timeline
bool GpuSurface::Render(const std::function<void(VkCommandBuffer)>& record, std::string* message) { return Render(record, message, VK_NULL_HANDLE, 0); }

//@own: one render into the image, ordered after the last by the timeline, also signalling the caller's timeline semaphore when given
bool GpuSurface::Render(const std::function<void(VkCommandBuffer)>& record, std::string* message, VkSemaphore also, uint64_t alsoValue) {
    std::string error;
    const VkSemaphoreSubmitInfo signal = At(also, alsoValue);
    const bool done = impl_->Submit(record, {}, {&signal, also != VK_NULL_HANDLE ? 1u : 0u}, error);
    if (!done && message != nullptr) *message = error;
    return done;
}

//@own: a use of the image between two binary semaphores: a swapchain image acquired and one to be presented
bool GpuSurface::RenderBetween(const std::function<void(VkCommandBuffer)>& record, VkSemaphore wait, VkSemaphore signal, std::string* message) {
    std::string error;
    const VkSemaphoreSubmitInfo before = At(wait, 0), after = At(signal, 0);
    const bool done = impl_->Submit(record, {&before, 1}, {&after, 1}, error);
    if (!done && message != nullptr) *message = error;
    return done;
}

} // namespace Glassier::Platform
