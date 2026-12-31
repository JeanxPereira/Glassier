#include "ContextImpl.h"

#include "Render/ChangedParts.h"
#include <Glassier/Render/GpuSurface.h>
#include "Render/Blend.h"
#include <Glassier/Render/Kernel.h>
#include "Render/SurfaceRules.h"
#include <Glassier/Runtime/Timing.h>

#include <algorithm>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>

namespace Glassier::Render {

namespace {

//@own: a Vulkan structure, zeroed, with its type
template <typename T>
T Make(VkStructureType type) {
    T value {};
    value.sType = type;
    return value;
}

// C12: the size of a block of device memory surfaces' images share (larger for an image that needs more).
constexpr VkDeviceSize kBlockBytes = VkDeviceSize {64} << 20;

} // namespace

//@own: Metal's pixel formats the surfaces take, as Vulkan's
VkFormat VulkanFormatOf(PixelFormat format) {
    switch (format) {
    case PixelFormat::Bgra8Unorm: return VK_FORMAT_B8G8R8A8_UNORM;
    case PixelFormat::Rgba16Unorm: return VK_FORMAT_R16G16B16A16_UNORM;
    case PixelFormat::Rgba16Float: return VK_FORMAT_R16G16B16A16_SFLOAT;
    default: return VK_FORMAT_UNDEFINED;
    }
}

//@own: a failed Vulkan call named in *error
bool Context::Impl::Check(VkResult result, const char* call, std::string* error) {
    if (result == VK_SUCCESS) return true;
    if (error != nullptr) *error = std::string(call) + " failed (" + std::to_string(static_cast<int>(result)) + ")";
    return false;
}

//@own: the ordinal of the last command buffer that completed (Context+5048), the timeline's value
std::uint64_t Context::Impl::Completed() const {
    std::uint64_t value = 0;
    if (timeline != VK_NULL_HANDLE) vkGetSemaphoreCounterValue(device, timeline, &value);
    return value;
}

//@own: a record's views and image destroyed and its range given back; the record freed
void Context::Impl::DestroyRecord(SurfaceRecord& record) {
    for (VkImageView view : record.attachments)
        if (view != VK_NULL_HANDLE) vkDestroyImageView(device, view, nullptr);
    for (VkImageView view : record.above)
        if (view != VK_NULL_HANDLE) vkDestroyImageView(device, view, nullptr);
    if (record.whole != VK_NULL_HANDLE) vkDestroyImageView(device, record.whole, nullptr);
    if (record.encoding != VK_NULL_HANDLE) vkDestroyImageView(device, record.encoding, nullptr);
    if (record.image != VK_NULL_HANDLE) vkDestroyImage(device, record.image, nullptr);
    if (record.block != nullptr) record.block->ranges.Free(record.offset, record.size);
    recordOf.erase(&record.surface);
    records.erase(record.self);
}

//@own: the finalized records whose last command buffer completed destroyed
void Context::Impl::DestroyDoomed() {
    const std::uint64_t completed = Completed();
    std::erase_if(doomed, [&](SurfaceRecord* record) {
        if (record->lastOrdinal > completed) return false;
        DestroyRecord(*record);
        return true;
    });
}

//@own: the bytes a cached surface counts for: its bounds' area times its bytes per pixel (+64 * +68 * state bits 16..20)
std::uint64_t Context::Impl::BytesOf(const Surface& surface) const {
    return static_cast<std::uint64_t>(surface.bounds.w) * static_cast<std::uint64_t>(surface.bounds.h) *
           ((surface.state >> 16) & 0x1F);
}

//@own: a cache item's surface released and its bytes taken off the total
void Context::Impl::DropCacheSurface(CacheItem& item, Context& context) {
    if (item.surface == nullptr) return;
    cacheBytes -= BytesOf(*item.surface);
    Surface* surface = item.surface;
    item.surface = nullptr;
    context.ReleaseSurface(surface);
}

//@own: the record of a context
Context::Context() : impl_(std::make_unique<Impl>()) {}

//@own: one Vulkan context over the shared GpuDevice in place of new_metal_context (C1): pool, samplers, timeline, the kernels registered
std::unique_ptr<Context> Context::Create(std::shared_ptr<Platform::GpuDevice> gpu, std::string* error) {
    if (!gpu) {
        if (error != nullptr) *error = "Context::Create: no device";
        return nullptr;
    }
    RegisterKernels();
    std::unique_ptr<Context> context(new Context());
    Impl& impl = *context->impl_;
    impl.gpu = std::move(gpu);
    impl.device = impl.gpu->Device();
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(impl.gpu->Physical(), &properties);
    impl.maxImageDimension = properties.limits.maxImageDimension2D;

    // ClampToZeroNearestMip: 39 and 40's constexpr sampler 0x7bff0000082a00 (clamp_to_zero, a border of transparent black);
    // ClampToEdgeLinearMip: the glass kernels' 0x7bff0000084a49; ClampToEdgeNoMip: the copy's (BoundSamplerOf), linear,
    // clamp-to-edge, its source one level; ClampToEdgeNearest: a field bound by bind_filter_surface at scale 1, nearest.
    for (int i = 0; i < 4; ++i) {
        VkSamplerCreateInfo info = Make<VkSamplerCreateInfo>(VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO);
        info.magFilter = i == 3 ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        info.minFilter = i == 3 ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        info.mipmapMode = i == 1 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        const VkSamplerAddressMode mode = i == 0 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.addressModeU = info.addressModeV = info.addressModeW = mode;
        info.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
        info.maxLod = i >= 2 ? 0.0f : VK_LOD_CLAMP_NONE;
        if (!impl.Check(vkCreateSampler(impl.device, &info, nullptr, &impl.samplers[i]), "vkCreateSampler", error)) return nullptr;
    }

    // The ordinals of the command buffers (Context+5040 submitted, +5048 completed) as one timeline semaphore.
    VkSemaphoreTypeCreateInfo type = Make<VkSemaphoreTypeCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO);
    type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    VkSemaphoreCreateInfo semaphore = Make<VkSemaphoreCreateInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO);
    semaphore.pNext = &type;
    if (!impl.Check(vkCreateSemaphore(impl.device, &semaphore, nullptr, &impl.timeline), "vkCreateSemaphore", error))
        return nullptr;

    // The buffer pool (Context+5056) at the device's least storage-buffer alignment: buffers of host-visible memory, mapped.
    Impl* self = &impl;
    impl.pool = std::make_unique<BufferPool>(
        properties.limits.minStorageBufferOffsetAlignment,
        [self](std::uint64_t length) -> std::optional<BufferPool::Buffer> {
            VkBufferCreateInfo info = Make<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
            info.size = length;
            info.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                         VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
            info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
            PoolBuffer made;
            if (vkCreateBuffer(self->device, &info, nullptr, &made.buffer) != VK_SUCCESS) return std::nullopt;
            VkMemoryRequirements requirements;
            vkGetBufferMemoryRequirements(self->device, made.buffer, &requirements);
            VkMemoryAllocateInfo allocate = Make<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
            allocate.allocationSize = requirements.size;
            allocate.memoryTypeIndex = self->gpu->MemoryType(
                requirements.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, true);
            void* bytes = nullptr;
            if (allocate.memoryTypeIndex == UINT32_MAX ||
                vkAllocateMemory(self->device, &allocate, nullptr, &made.memory) != VK_SUCCESS) {
                vkDestroyBuffer(self->device, made.buffer, nullptr);
                return std::nullopt;
            }
            ++self->statistics.memoryAllocations;
            if (vkBindBufferMemory(self->device, made.buffer, made.memory, 0) != VK_SUCCESS ||
                vkMapMemory(self->device, made.memory, 0, VK_WHOLE_SIZE, 0, &bytes) != VK_SUCCESS) {
                vkDestroyBuffer(self->device, made.buffer, nullptr);
                vkFreeMemory(self->device, made.memory, nullptr);
                return std::nullopt;
            }
            made.bytes = static_cast<std::byte*>(bytes);
            const std::uint32_t id = self->nextBufferId++;
            self->poolBuffers[id] = made;
            return BufferPool::Buffer {id, length, static_cast<std::byte*>(bytes)};
        },
        [self](const BufferPool::Buffer& buffer) {
            const auto it = self->poolBuffers.find(buffer.id);
            if (it == self->poolBuffers.end()) return;
            vkDestroyBuffer(self->device, it->second.buffer, nullptr);
            vkFreeMemory(self->device, it->second.memory, nullptr);
            self->poolBuffers.erase(it);
        });
    impl.storageAlignment = std::max<VkDeviceSize>(1, properties.limits.minStorageBufferOffsetAlignment);

    VkCommandPoolCreateInfo poolInfo = Make<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = impl.gpu->QueueFamily();
    if (!impl.Check(vkCreateCommandPool(impl.device, &poolInfo, nullptr, &impl.commandPool), "vkCreateCommandPool", error))
        return nullptr;
    impl.frame = std::make_unique<Frame>(*context);
    return context;
}

//@own: the context's objects destroyed once its last command buffer completed
Context::~Context() {
    Impl& impl = *impl_;
    if (impl.device == VK_NULL_HANDLE) return;
    if (impl.timeline != VK_NULL_HANDLE && impl.submitted > 0) {
        VkSemaphoreWaitInfo wait = Make<VkSemaphoreWaitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO);
        wait.semaphoreCount = 1;
        wait.pSemaphores = &impl.timeline;
        wait.pValues = &impl.submitted;
        vkWaitSemaphores(impl.device, &wait, std::numeric_limits<std::uint64_t>::max());
    }
    while (!impl.records.empty()) impl.DestroyRecord(impl.records.front());
    for (auto& [id, buffer] : impl.arenaBuffers) {
        vkDestroyBuffer(impl.device, buffer.buffer, nullptr);
        vkFreeMemory(impl.device, buffer.memory, nullptr);
    }
    for (auto& [id, pipeline] : impl.compute) {
        vkDestroyPipeline(impl.device, pipeline.pipeline, nullptr);
        vkDestroyPipelineLayout(impl.device, pipeline.layout, nullptr);
        vkDestroyDescriptorSetLayout(impl.device, pipeline.set, nullptr);
    }
    for (auto& [key, pipeline] : impl.meshPipelines) {
        vkDestroyPipeline(impl.device, pipeline.pipeline, nullptr);
        vkDestroyPipelineLayout(impl.device, pipeline.layout, nullptr);
        vkDestroyDescriptorSetLayout(impl.device, pipeline.set, nullptr);
    }
    for (auto& [spec, entry] : impl.pipelines) vkDestroyPipeline(impl.device, entry.pipeline, nullptr);
    for (auto& [pipeline, ordinal] : impl.doomedPipelines) vkDestroyPipeline(impl.device, pipeline, nullptr);
    for (auto& [key, layout] : impl.layouts) {
        vkDestroyPipelineLayout(impl.device, layout.layout, nullptr);
        vkDestroyDescriptorSetLayout(impl.device, layout.set, nullptr);
    }
    for (auto& [key, module] : impl.modules) vkDestroyShaderModule(impl.device, module, nullptr);
    for (CommandSlot& slot : impl.slots)
        for (const VkDescriptorPool pool : slot.descriptors) vkDestroyDescriptorPool(impl.device, pool, nullptr);
    if (impl.commandPool != VK_NULL_HANDLE) vkDestroyCommandPool(impl.device, impl.commandPool, nullptr);
    if (impl.pool) {
        impl.pool->Flush(impl.submitted, true);
        impl.pool->ReleaseAll();
    }
    for (auto& [id, buffer] : impl.poolBuffers) {
        vkDestroyBuffer(impl.device, buffer.buffer, nullptr);
        vkFreeMemory(impl.device, buffer.memory, nullptr);
    }
    for (MemoryBlock& block : impl.blocks) vkFreeMemory(impl.device, block.memory, nullptr);
    for (VkSampler sampler : impl.samplers)
        if (sampler != VK_NULL_HANDLE) vkDestroySampler(impl.device, sampler, nullptr);
    if (impl.timeline != VK_NULL_HANDLE) vkDestroySemaphore(impl.device, impl.timeline, nullptr);
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext18destination_formatEv
PixelFormat Context::DestinationFormat() const {
    return impl_->destinationFormat;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext24set_destination_texturesEmPmmb
void Context::SetDestinationFormat(PixelFormat format) {
    // The store of the destination's format at Context+3832; stages 1 to 3 have no destination surface (P10).
    impl_->destinationFormat = format;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext30create_surface_with_propertiesEiRKNS_6BoundsEjRKNS0_7Context17SurfacePropertiesEPK10__CFString
Surface* Context::CreateSurface(const Bounds& bounds, std::uint32_t flags, const SurfaceProperties& properties,
                                std::string_view name, std::string* error) {
    Impl& impl = *impl_;
    // A width or height below 1, or a side above Context+3696 (the device's limit), is refused.
    if (bounds.w < 1 || bounds.h < 1 || static_cast<std::uint32_t>(bounds.w) > impl.maxImageDimension ||
        static_cast<std::uint32_t>(bounds.h) > impl.maxImageDimension) {
        if (error != nullptr)
            *error = "CreateSurface: a surface of " + std::to_string(bounds.w) + " x " + std::to_string(bounds.h) +
                     " (sides from 1 to " + std::to_string(impl.maxImageDimension) + ")";
        return nullptr;
    }
    if ((flags & kExactSize) == 0)
        throw std::logic_error("CreateSurface: a size rounded as read waits for C7 (stage 2); stage 1 asks kExactSize");
    if ((flags & kMipmapped) != 0 && (flags & kMipLevels) == 0)
        throw std::logic_error("CreateSurface: a full mip chain (0x40 without 0x200) has no stage 1 request");
    if ((flags & kMipLevels) != 0 && properties.levels == 0)
        throw std::logic_error("CreateSurface: desired_mipmap_levels != 0 (ogl-metal.mm:15185)");
    const PixelFormat format = SurfacePixelFormat(impl.destinationFormat, flags, properties);
    SurfaceRequest wanted;
    wanted.width = bounds.w;
    wanted.height = bounds.h;
    wanted.features = SurfaceFeatures(flags, false, format);
    wanted.format = format;
    wanted.levels = (flags & kMipLevels) != 0 ? properties.levels : 1;

    // The recycle list, the least waste first (the first of equals).
    SurfaceRecord* taken = nullptr;
    std::int64_t least = std::numeric_limits<std::int64_t>::max();
    for (SurfaceRecord* listed : impl.recycle) {
        if (!RecycleMatches(listed->surface, wanted, impl.encoders)) continue;
        const std::int64_t waste = RecycleWaste(listed->surface, wanted);
        if (waste < least) {
            least = waste;
            taken = listed;
        }
    }
    if (taken != nullptr) {
        impl.recycle.remove(taken);
        taken->list = SurfaceList::None;
        Recycle(taken->surface, bounds, wanted);
        taken->surface.origin_x = bounds.x, taken->surface.origin_y = bounds.y;
        taken->surface.extent_w = bounds.w, taken->surface.extent_h = bounds.h;
        taken->references = 1;
        taken->name = name;
        TrackSurface(&taken->surface);
        return &taken->surface;
    }

    SurfaceRecord& record = impl.records.emplace_back();
    record.self = std::prev(impl.records.end());
    impl.recordOf[&record.surface] = &record;
    Surface& s = record.surface;
    s.width = bounds.w, s.height = bounds.h;   // under kExactSize the texture is the size asked
    s.origin_x = bounds.x, s.origin_y = bounds.y;
    s.extent_w = bounds.w, s.extent_h = bounds.h;
    s.bounds = bounds;
    s.format = format;
    s.levels = wanted.levels;
    s.features = wanted.features;
    // (0x10000000 | count & 1 | Bpp << 16): one bindable texture, its bytes per pixel, texel coordinates.
    s.state = kBindable | (BytesPerPixel(format) << 16) | (1u << 28);
    s.usedWidth = std::min(bounds.w + 1, s.width);
    s.usedHeight = std::min(bounds.h + 1, s.height);
    record.references = 1;
    record.name = name;
    if (!MakeImage(&s, error)) {
        impl.DestroyRecord(record);
        return nullptr;
    }
    TrackSurface(&s);
    return &s;
}

//@re D QuartzCore __ZN2CA3OGL7Context13track_surfaceEPNS0_7SurfaceE
void Context::TrackSurface(Surface* surface) {
    SurfaceRecord* record = impl_->recordOf.at(surface);
    // By feature 0x400: Context+104 persistent, else Context+96 transient.
    if ((surface->features & kPersistent) != 0) {
        impl_->persistent.push_front(record);
        record->list = SurfaceList::Persistent;
    } else {
        impl_->transient.push_front(record);
        record->list = SurfaceList::Transient;
    }
}

//@own: one image per surface bound into a 64 MiB block through MemoryRanges (C3, C12)
bool Context::MakeImage(Surface* surface, std::string* error) {
    Impl& impl = *impl_;
    SurfaceRecord& record = *impl.recordOf.at(surface);
    const VkFormat format = VulkanFormatOf(surface->format);
    if (format == VK_FORMAT_UNDEFINED) {
        if (error != nullptr) *error = "CreateSurface: pixel format " + std::to_string(static_cast<int>(surface->format)) + " has no image";
        return false;
    }
    VkImageCreateInfo info = Make<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {static_cast<std::uint32_t>(surface->width), static_cast<std::uint32_t>(surface->height), 1};
    info.mipLevels = surface->levels;
    info.arrayLayers = 1;
    info.samples = VK_SAMPLE_COUNT_1_BIT;
    info.tiling = VK_IMAGE_TILING_OPTIMAL;
    // Input attachment: a draw that reads the destination (blend 43) reads its target in place.
    info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                 VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
    info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    // The two formats named, so that the image is still kept compressed.
    constexpr VkFormat kBoth[2] = {VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_B8G8R8A8_SRGB};
    VkImageFormatListCreateInfo formats = Make<VkImageFormatListCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO);
    formats.viewFormatCount = 2;
    formats.pViewFormats = kBoth;
    if (record.encodes) info.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT, info.pNext = &formats;
    if (!impl.Check(vkCreateImage(impl.device, &info, nullptr, &record.image), "vkCreateImage", error)) return false;
    VkMemoryRequirements requirements;
    vkGetImageMemoryRequirements(impl.device, record.image, &requirements);
    const std::uint32_t type = impl.gpu->MemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, false);
    std::optional<std::uint64_t> at;
    MemoryBlock* block = nullptr;
    for (MemoryBlock& candidate : impl.blocks) {
        if (candidate.type != type) continue;
        at = candidate.ranges.Allocate(requirements.size, requirements.alignment);
        if (at) {
            block = &candidate;
            break;
        }
    }
    if (block == nullptr) {
        VkMemoryAllocateInfo allocate = Make<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        allocate.allocationSize = std::max(kBlockBytes, requirements.size);
        allocate.memoryTypeIndex = type;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        if (!impl.Check(vkAllocateMemory(impl.device, &allocate, nullptr, &memory), "vkAllocateMemory", error)) return false;
        ++impl.statistics.memoryAllocations;
        block = &impl.blocks.emplace_back();
        block->memory = memory;
        block->type = type;
        block->ranges = MemoryRanges(allocate.allocationSize);
        at = block->ranges.Allocate(requirements.size, requirements.alignment);
    }
    record.block = block;
    record.offset = *at;
    record.size = requirements.size;
    if (!impl.Check(vkBindImageMemory(impl.device, record.image, block->memory, record.offset), "vkBindImageMemory", error))
        return false;
    VkImageViewCreateInfo view = Make<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
    view.image = record.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.format = format;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, surface->levels, 0, 1};
    if (!impl.Check(vkCreateImageView(impl.device, &view, nullptr, &record.whole), "vkCreateImageView", error)) return false;
    record.attachments.assign(surface->levels, VK_NULL_HANDLE);
    for (std::uint32_t level = 0; level < surface->levels; ++level) {
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, level, 1, 0, 1};
        if (!impl.Check(vkCreateImageView(impl.device, &view, nullptr, &record.attachments[level]), "vkCreateImageView", error))
            return false;
    }
    if (!record.encodes) return true;
    view.format = VK_FORMAT_B8G8R8A8_SRGB;
    view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    return impl.Check(vkCreateImageView(impl.device, &view, nullptr, &record.encoding), "vkCreateImageView", error);
}

//@own: the reference count at +0 taken, as release_surface's callers take it inline
void Context::RetainSurface(Surface* surface) {
    if (surface == nullptr) return;
    SurfaceRecord* record = impl_->recordOf.at(surface);
    ++record->references;
}

//@re D QuartzCore __ZN2CA3OGL7Context15release_surfaceEPNS0_7SurfaceE
void Context::ReleaseSurface(Surface* surface) {
    Impl& impl = *impl_;
    if (surface == nullptr) return;
    SurfaceRecord* record = impl.recordOf.at(surface);
    if (record->references == 0 || --record->references != 0) return;
    impl.frame->ForgetSurface(surface);
    // Unlinked from its tracked list.
    if (record->list == SurfaceList::Transient) impl.transient.remove(record);
    if (record->list == SurfaceList::Persistent) impl.persistent.remove(record);
    record->list = SurfaceList::None;
    // +156 bit 0: finalize_surface at once (0x18dd4f664); else +0 = ReleaseLife (40 or 4) and pushed on Context+88.
    if ((surface->marks & kNeverRecycled) != 0) {
        FinalizeSurface(surface);
        return;
    }
    record->references = ReleaseLife(surface->marks);
    impl.recycle.push_front(record);
    record->list = SurfaceList::Recycle;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext16finalize_surfaceEPNS0_7SurfaceE
void Context::FinalizeSurface(Surface* surface) {
    Impl& impl = *impl_;
    SurfaceRecord* record = impl.recordOf.at(surface);
    // The textures released (finalize_surface_textures) and the record freed; the image waits for the command buffers that
    // used it.
    if (record->lastOrdinal <= impl.Completed()) {
        impl.DestroyRecord(*record);
        return;
    }
    impl.doomed.push_back(record);
}

//@re D QuartzCore __ZN2CA3OGL7Context7collectEb
void Context::Collect(bool all) {
    Impl& impl = *impl_;
    // Renderer::collect stores the update's seed in Context+676 before it calls collect.
    ++impl.seed;
    // Cache items: one not fetched for more than 29 frames (CMP W8, #0x1D at 0x18dd4e6c8), or any while the bytes held pass
    // the limit, or every one when collecting all, freed and its surface released; from the oldest end.
    for (auto it = impl.cache.end(); it != impl.cache.begin();) {
        --it;
        if (all || impl.seed - it->seed > 29 || impl.cacheBytes > impl.cacheLimit) {
            impl.DropCacheSurface(*it, *this);
            it = impl.cache.erase(it);
        }
    }
    for (Texture& texture : impl.textures) DropSmaller(texture, all);
    // The recycle list (the loop at 0x18dd4e8ac): +0 -= 1; at 0, or always when collecting all, unlinked and finalized.
    for (auto it = impl.recycle.begin(); it != impl.recycle.end();) {
        SurfaceRecord* record = *it;
        if (all || --record->references == 0) {
            it = impl.recycle.erase(it);
            record->list = SurfaceList::None;
            FinalizeSurface(&record->surface);
        } else {
            ++it;
        }
    }
    impl.DestroyDoomed();
    // MetalContext::collect: pool_flush(Context+5048, 0); with all, both deques emptied.
    impl.pool->Flush(impl.Completed(), false);
    if (all) impl.pool->ReleaseAll();
}

//@re D QuartzCore __ZN2CA3OGL7Context5purgeEb
void Context::Purge() {
    // Context::purge collects everything; MetalContext::purge(true) releases the rest (heaps and shaders are not kept here).
    Collect(true);
}

//@re D QuartzCore __ZN2CA3OGL7Context11cache_fetchERKNS_6Render7CacheIdE
CacheItem* Context::CacheFetch(CacheId id) {
    Impl& impl = *impl_;
    if (id.number == 0) return nullptr;
    auto it = std::find_if(impl.cache.begin(), impl.cache.end(), [&](const CacheItem& item) { return item.id.number == id.number; });
    if (it == impl.cache.end()) {
        impl.cache.emplace_front();
        it = impl.cache.begin();
        it->id = id;
    } else if (it->id.seed != id.seed) {
        // A different second word drops the surface and resets the bounds.
        impl.DropCacheSurface(*it, *this);
        it->rect = CacheItem {}.rect;
        it->id.seed = id.seed;
    }
    // Moved to the list's head and stamped with Context+676.
    impl.cache.splice(impl.cache.begin(), impl.cache, it);
    it->seed = impl.seed;
    return &*it;
}

//@re D QuartzCore __ZN2CA3OGL7Context17cache_set_surfaceEPNS1_9CacheItemEPNS0_7SurfaceE
void Context::CacheSetSurface(CacheItem* item, Surface* surface) {
    Impl& impl = *impl_;
    if (item == nullptr) return;
    impl.DropCacheSurface(*item, *this);
    if (surface == nullptr) return;
    const std::uint64_t bytes = impl.BytesOf(*surface);
    // Kept only if the total stays at or under Context+1000 after dropping, from the oldest end, the items of earlier frames.
    for (auto it = impl.cache.end(); it != impl.cache.begin() && impl.cacheBytes + bytes > impl.cacheLimit;) {
        --it;
        if (&*it != item && it->seed != impl.seed) impl.DropCacheSurface(*it, *this);
    }
    if (impl.cacheBytes + bytes > impl.cacheLimit) return;
    RetainSurface(surface);
    item->surface = surface;
    impl.cacheBytes += bytes;
}

//@own: the item's +28, which CacheNode::compute_dod and cache_fetch write
Bounds& Context::CacheRect(CacheItem* item) {
    return item->rect;
}

//@own: the item's +48
const Surface* Context::CacheSurfaceOf(const CacheItem* item) const {
    return item->surface;
}

//@re D QuartzCore __ZN2CA3OGL7Context17cache_get_surfaceEPNS1_9CacheItemERKNS_6BoundsEPKNS_9TransformE
Surface* Context::CacheGetSurface(CacheItem* item, const Bounds& asked) {
    if (item == nullptr || item->surface == nullptr) return nullptr;
    const Bounds& held = item->surface->bounds;
    // Dropped when the rectangle asked is not inside what the surface holds.
    const bool inside = asked.x >= held.x && asked.y >= held.y && asked.x + asked.w <= held.x + held.w &&
                        asked.y + asked.h <= held.y + held.h;
    if (!inside) {
        impl_->DropCacheSurface(*item, *this);
        return nullptr;
    }
    return item->surface;
}

//@own: the open frame's failure
const std::string& Context::Failure() const {
    return impl_->failure;
}

//@own: the counters of D19
const Statistics& Context::Stats() const {
    Impl& impl = *impl_;
    impl.statistics.tracked = impl.transient.size() + impl.persistent.size();
    impl.statistics.recycled = impl.recycle.size();
    impl.statistics.cacheBytes = impl.cacheBytes;
    impl.statistics.pipelines = impl.pipelines.size() + impl.compute.size();
    impl.statistics.stagingWaiting = impl.pool->RetiredCount();
    return impl.statistics;
}

} // namespace Glassier::Render

// ---- Frames (RC section Passes; decisions 4 to 6) ----

namespace Glassier::Render {

namespace {

//@own: the bytes of one texel of a surface format
std::uint64_t TexelBytesOf(PixelFormat format) {
    return format == PixelFormat::Bgra8Unorm ? 4 : 8;
}

//@own: nearbyint of a value of [0, 2^23) under the default rounding mode, without the library call
inline float RoundToEven(float v) {
    constexpr float kTwo23 = 8388608.0f;
    return (v + kTwo23) - kTwo23;
}

//@own: IEEE binary16 from a float, rounded to nearest even (FCVT H, S under the default rounding mode)
std::uint16_t HalfOf(float value) {
    const std::uint32_t f = std::bit_cast<std::uint32_t>(value);
    const std::uint32_t sign = (f >> 16) & 0x8000u;
    const std::uint32_t magnitude = f & 0x7FFFFFFFu;
    if (magnitude >= 0x7F800000u) return static_cast<std::uint16_t>(sign | 0x7C00u | (magnitude > 0x7F800000u ? 0x200u : 0u));
    if (magnitude >= 0x477FF000u) return static_cast<std::uint16_t>(sign | 0x7C00u);   // rounds past 65504
    if (magnitude < 0x38800000u) {                                                      // below the least normal half
        if (magnitude < 0x33000000u) return static_cast<std::uint16_t>(sign);
        const std::uint32_t mantissa = (magnitude & 0x7FFFFFu) | 0x800000u;
        const int shift = 126 - static_cast<int>(magnitude >> 23);
        const std::uint32_t kept = mantissa >> shift;
        const std::uint32_t rest = mantissa & ((1u << shift) - 1u);
        const std::uint32_t half = 1u << (shift - 1);
        const std::uint32_t rounded = kept + ((rest > half || (rest == half && (kept & 1u))) ? 1u : 0u);
        return static_cast<std::uint16_t>(sign | rounded);
    }
    const std::uint32_t biased = magnitude - 0x38000000u;   // exponent rebased from 127 to 15
    const std::uint32_t kept = biased >> 13;
    const std::uint32_t rest = biased & 0x1FFFu;
    const std::uint32_t rounded = kept + ((rest > 0x1000u || (rest == 0x1000u && (kept & 1u))) ? 1u : 0u);
    return static_cast<std::uint16_t>(sign | rounded);
}

//@own: a float from IEEE binary16
float FloatOf(std::uint16_t half) {
    const std::uint32_t sign = static_cast<std::uint32_t>(half & 0x8000u) << 16;
    const std::uint32_t exponent = (half >> 10) & 0x1Fu;
    const std::uint32_t mantissa = half & 0x3FFu;
    if (exponent == 0) {
        const float value = std::ldexp(static_cast<float>(mantissa), -24);
        return sign ? -value : value;
    }
    if (exponent == 31) return std::bit_cast<float>(sign | 0x7F800000u | (mantissa << 13));
    return std::bit_cast<float>(sign | ((exponent + 112u) << 23) | (mantissa << 13));
}

//@own: RGBA floats stored as the format's texels (BGRA bytes for BGRA8Unorm, rounded to nearest and clamped as unorm is)
void StoreTexels(PixelFormat format, std::span<const float> rgba, unsigned char* out) {
    const auto unorm = [](float v, float scale) { return RoundToEven(std::clamp(std::isnan(v) ? 0.0f : v, 0.0f, 1.0f) * scale); };
    if (format == PixelFormat::Bgra8Unorm) {
        for (std::size_t i = 0; i < rgba.size(); i += 4) {
            const std::uint32_t texel = static_cast<std::uint32_t>(unorm(rgba[i + 2], 255.0f)) |
                                        static_cast<std::uint32_t>(unorm(rgba[i + 1], 255.0f)) << 8 |
                                        static_cast<std::uint32_t>(unorm(rgba[i], 255.0f)) << 16 |
                                        static_cast<std::uint32_t>(unorm(rgba[i + 3], 255.0f)) << 24;
            std::memcpy(out + i, &texel, 4);
        }
        return;
    }
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
        for (std::size_t k = 0; k < 4; ++k) {
            const std::uint16_t word = format == PixelFormat::Rgba16Unorm ? static_cast<std::uint16_t>(unorm(rgba[i + k], 65535.0f))
                                                                          : HalfOf(rgba[i + k]);
            std::memcpy(out + 2 * (i + k), &word, 2);
        }
    }
}

//@own: a format's texels read as RGBA floats
void LoadTexels(PixelFormat format, const unsigned char* in, std::span<float> rgba) {
    for (std::size_t i = 0; i < rgba.size(); i += 4) {
        if (format == PixelFormat::Bgra8Unorm) {
            const unsigned char* t = in + i;
            rgba[i] = static_cast<float>(t[2]) / 255.0f;
            rgba[i + 1] = static_cast<float>(t[1]) / 255.0f;
            rgba[i + 2] = static_cast<float>(t[0]) / 255.0f;
            rgba[i + 3] = static_cast<float>(t[3]) / 255.0f;
            continue;
        }
        for (std::size_t k = 0; k < 4; ++k) {
            std::uint16_t word;
            std::memcpy(&word, in + 2 * (i + k), 2);
            rgba[i + k] = format == PixelFormat::Rgba16Unorm ? static_cast<float>(word) / 65535.0f : FloatOf(word);
        }
    }
}

//@own: a Vulkan structure, zeroed, with its type (for the frame's half of the file)
template <typename T>
T Zeroed(VkStructureType type) {
    T value {};
    value.sType = type;
    return value;
}

} // namespace

//@own: the first failing Vulkan call of a frame named in the frame's failure
bool Context::Impl::Fail(VkResult result, const char* call) {
    if (result == VK_SUCCESS) return true;
    if (failure.empty()) failure = std::string(call) + " failed: VkResult " + std::to_string(result);
    return false;
}

//@own: the Vulkan buffer a range lies in
VkBuffer Context::Impl::BufferOf(const BufferRange& range) const {
    if (range.arena == Arena::Staging) {
        const auto it = poolBuffers.find(range.buffer);
        return it == poolBuffers.end() ? VK_NULL_HANDLE : it->second.buffer;
    }
    const auto it = arenaBuffers.find(range.buffer);
    return it == arenaBuffers.end() ? VK_NULL_HANDLE : it->second.buffer;
}

//@own: an arena buffer used by the command buffer being recorded
void Context::Impl::Used(const BufferRange& range) {
    if (range.arena == Arena::Staging) return;   // the pool's ordinal covers it
    const auto it = arenaBuffers.find(range.buffer);
    if (it != arenaBuffers.end()) it->second.lastOrdinal = submitted + 1;
}

//@own: a surface's image used by the command buffer being recorded: moved to the general layout the first time
void Context::Impl::Used(SurfaceRecord& record) {
    record.lastOrdinal = submitted + 1;
    if (record.laidOut != 0) return;
    VkImageMemoryBarrier2 barrier = Zeroed<VkImageMemoryBarrier2>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2);
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_NONE;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = record.image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, 1};
    VkDependencyInfo dependency = Zeroed<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
    record.laidOut = submitted + 1;
}

//@own: a buffer of an arena, of the first memory kind of `wanted` the device has, mapped when host-visible
std::optional<std::uint32_t> Context::Impl::MakeArenaBuffer(std::uint64_t size, VkBufferUsageFlags usage,
                                                            std::span<const VkMemoryPropertyFlags> wanted, std::string* error) {
    ArenaBuffer made;
    VkBufferCreateInfo info = Zeroed<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
    info.size = size;
    info.usage = usage;
    info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (!Check(vkCreateBuffer(device, &info, nullptr, &made.buffer), "vkCreateBuffer", error)) return std::nullopt;
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(device, made.buffer, &requirements);
    std::uint32_t type = UINT32_MAX;
    for (const VkMemoryPropertyFlags want : wanted) {
        type = gpu->MemoryType(requirements.memoryTypeBits, want, true);
        if (type != UINT32_MAX) break;
    }
    const auto drop = [&](const char* why) {
        vkDestroyBuffer(device, made.buffer, nullptr);
        if (made.memory != VK_NULL_HANDLE) vkFreeMemory(device, made.memory, nullptr);
        if (error != nullptr && why != nullptr) *error = why;
        return std::nullopt;
    };
    if (type == UINT32_MAX) return drop("no memory type for an arena buffer");
    VkMemoryAllocateInfo allocate = Zeroed<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
    allocate.allocationSize = requirements.size;
    allocate.memoryTypeIndex = type;
    if (!Check(vkAllocateMemory(device, &allocate, nullptr, &made.memory), "vkAllocateMemory", error)) return drop(nullptr);
    ++statistics.memoryAllocations;
    if (!Check(vkBindBufferMemory(device, made.buffer, made.memory, 0), "vkBindBufferMemory", error)) return drop(nullptr);
    VkPhysicalDeviceMemoryProperties memory;
    vkGetPhysicalDeviceMemoryProperties(gpu->Physical(), &memory);
    made.flags = memory.memoryTypes[type].propertyFlags;
    if ((made.flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0) {
        void* mapped = nullptr;
        if (!Check(vkMapMemory(device, made.memory, 0, VK_WHOLE_SIZE, 0, &mapped), "vkMapMemory", error)) return drop(nullptr);
        made.bytes = static_cast<std::byte*>(mapped);
    }
    made.capacity = size;
    const std::uint32_t id = nextBufferId++;
    arenaBuffers[id] = made;
    return id;
}

//@own: an arena buffer destroyed
void Context::Impl::DestroyArenaBuffer(std::uint32_t id) {
    const auto it = arenaBuffers.find(id);
    if (it == arenaBuffers.end()) return;
    vkDestroyBuffer(device, it->second.buffer, nullptr);
    vkFreeMemory(device, it->second.memory, nullptr);
    arenaBuffers.erase(it);
}

//@own: the arena buffers replaced by larger ones released once the command buffers that used them completed
void Context::Impl::ReleaseRetired() {
    const std::uint64_t completed = Completed();
    std::erase_if(retired, [&](std::uint32_t id) {
        const auto it = arenaBuffers.find(id);
        if (it != arenaBuffers.end() && it->second.lastOrdinal > completed) return false;
        DestroyArenaBuffer(id);
        return true;
    });
}

//@own: a compute kernel's pipeline, made the first time it is dispatched
const ComputePipeline* Context::Impl::PipelineOf(KernelId id) {
    const auto found = compute.find(id);
    if (found != compute.end()) return &found->second;
    const Kernel& kernel = KernelRegistry::Of(id);
    if (kernel.compute.empty()) {
        if (failure.empty()) failure = "Dispatch: " + std::string(kernel.name) + " is not a compute kernel";
        return nullptr;
    }
    ComputePipeline made;
    std::vector<VkDescriptorSetLayoutBinding> entries(kernel.bindings.size());
    for (std::size_t i = 0; i < entries.size(); ++i) {
        entries[i] = {};
        entries[i].binding = kernel.bindings[i].binding;
        entries[i].descriptorCount = 1;
        entries[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        entries[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
    }
    VkDescriptorSetLayoutCreateInfo setInfo = Zeroed<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    setInfo.bindingCount = static_cast<std::uint32_t>(entries.size());
    setInfo.pBindings = entries.data();
    if (!Fail(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &made.set), "vkCreateDescriptorSetLayout")) return nullptr;
    const VkPushConstantRange push {VK_SHADER_STAGE_COMPUTE_BIT, 0, kernel.constantBytes};
    VkPipelineLayoutCreateInfo layoutInfo = Zeroed<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &made.set;
    layoutInfo.pushConstantRangeCount = kernel.constantBytes > 0 ? 1 : 0;
    layoutInfo.pPushConstantRanges = &push;
    if (!Fail(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &made.layout), "vkCreatePipelineLayout")) {
        vkDestroyDescriptorSetLayout(device, made.set, nullptr);
        return nullptr;
    }
    VkShaderModuleCreateInfo moduleInfo = Zeroed<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
    moduleInfo.codeSize = kernel.compute.size() * sizeof(std::uint32_t);
    moduleInfo.pCode = kernel.compute.data();
    VkShaderModule module = VK_NULL_HANDLE;
    VkResult result = vkCreateShaderModule(device, &moduleInfo, nullptr, &module);
    if (result == VK_SUCCESS) {
        VkComputePipelineCreateInfo info = Zeroed<VkComputePipelineCreateInfo>(VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO);
        info.stage = Zeroed<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
        info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        info.stage.module = module;
        info.stage.pName = "main";
        info.layout = made.layout;
        result = vkCreateComputePipelines(device, gpu->PipelineCache(), 1, &info, nullptr, &made.pipeline);
        vkDestroyShaderModule(device, module, nullptr);
        if (result == VK_SUCCESS) gpu->RequestPipelineCacheSave();
    }
    if (!Fail(result, "vkCreateComputePipelines")) {
        vkDestroyPipelineLayout(device, made.layout, nullptr);
        vkDestroyDescriptorSetLayout(device, made.set, nullptr);
        return nullptr;
    }
    return &compute.emplace(id, made).first->second;
}

//@own: what a pass, a copy or a dispatch wrote made visible to the next pass's sampling and attachment and to copies (today's barrier, decision 12)
void Context::Impl::Barrier() {
    VkMemoryBarrier2 barrier = Zeroed<VkMemoryBarrier2>(VK_STRUCTURE_TYPE_MEMORY_BARRIER_2);
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT |
                           VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT |
                           VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT | VK_ACCESS_2_INPUT_ATTACHMENT_READ_BIT |
                            VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT |
                            VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT;
    VkDependencyInfo dependency = Zeroed<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
}

//@own: every earlier command's writes done and visible to every later command and to the host (today's FullBarrier, with the host's reads of the Read arena)
void Context::Impl::FullBarrier() {
    VkMemoryBarrier2 barrier = Zeroed<VkMemoryBarrier2>(VK_STRUCTURE_TYPE_MEMORY_BARRIER_2);
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT | VK_PIPELINE_STAGE_2_HOST_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_HOST_READ_BIT;
    VkDependencyInfo dependency = Zeroed<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext20start_command_bufferEyPKc
bool Context::StartCommandBuffer(std::string* error) {
    Impl& impl = *impl_;
    if (impl.open != nullptr) return true;
    const std::uint64_t completed = impl.Completed();
    CommandSlot* slot = nullptr;
    for (CommandSlot& candidate : impl.slots)
        if (candidate.ordinal <= completed) {
            slot = &candidate;
            break;
        }
    if (slot == nullptr) {
        CommandSlot made;
        VkCommandBufferAllocateInfo allocate = Zeroed<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
        allocate.commandPool = impl.commandPool;
        allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        allocate.commandBufferCount = 1;
        if (!impl.Check(vkAllocateCommandBuffers(impl.device, &allocate, &made.primary), "vkAllocateCommandBuffers", error))
            return false;
        allocate.level = VK_COMMAND_BUFFER_LEVEL_SECONDARY;
        if (!impl.Check(vkAllocateCommandBuffers(impl.device, &allocate, &made.secondary), "vkAllocateCommandBuffers", error))
            return false;
        slot = &impl.slots.emplace_back(made);
    }
    for (const VkDescriptorPool pool : slot->descriptors)
        if (!impl.Check(vkResetDescriptorPool(impl.device, pool, 0), "vkResetDescriptorPool", error)) return false;
    slot->pool = 0;
    impl.commands = impl.present != nullptr ? slot->secondary : slot->primary;
    if (!impl.Check(vkResetCommandBuffer(impl.commands, 0), "vkResetCommandBuffer", error)) return false;
    VkCommandBufferInheritanceInfo inheritance = Zeroed<VkCommandBufferInheritanceInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_INHERITANCE_INFO);
    VkCommandBufferBeginInfo begin = Zeroed<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (impl.present != nullptr) begin.pInheritanceInfo = &inheritance;
    if (!impl.Check(vkBeginCommandBuffer(impl.commands, &begin), "vkBeginCommandBuffer", error)) return false;
    impl.open = slot;
    impl.pool->StartCommandBuffer(impl.submitted + 1);
    // An earlier command buffer's use of the arenas and images ends before this one writes them.
    impl.FullBarrier();
    return true;
}

// Vulkan's sets come from pools of a size said beforehand, and a frame's draws are as many as its tree asks: past one pool another is made, and
// kept with the slot.
//@own: a descriptor set from the open slot's pools
VkDescriptorSet Context::Impl::SetOf(VkDescriptorSetLayout layout) {
    VkDescriptorSetAllocateInfo allocate = Zeroed<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
    allocate.descriptorSetCount = 1;
    allocate.pSetLayouts = &layout;
    for (;; ++open->pool) {
        const bool made = open->pool == open->descriptors.size();
        if (made) {
            const VkDescriptorPoolSize sizes[5] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2048},
                                                   {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 512},
                                                   {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 512},
                                                   {VK_DESCRIPTOR_TYPE_SAMPLER, 512},
                                                   {VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT, 512}};
            VkDescriptorPoolCreateInfo info = Zeroed<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
            info.maxSets = 512;
            info.poolSizeCount = 5;
            info.pPoolSizes = sizes;
            VkDescriptorPool pool = VK_NULL_HANDLE;
            if (!Fail(vkCreateDescriptorPool(device, &info, nullptr, &pool), "vkCreateDescriptorPool")) return VK_NULL_HANDLE;
            open->descriptors.push_back(pool);
        }
        allocate.descriptorPool = open->descriptors[open->pool];
        VkDescriptorSet set = VK_NULL_HANDLE;
        const VkResult result = vkAllocateDescriptorSets(device, &allocate, &set);
        if (!made && (result == VK_ERROR_OUT_OF_POOL_MEMORY || result == VK_ERROR_FRAGMENTED_POOL)) continue;
        return Fail(result, "vkAllocateDescriptorSets") ? set : VK_NULL_HANDLE;
    }
}

//@re D QuartzCore __ZN2CA3OGL7Context15begin_renderingEPKNS0_6GstateE
Frame* Context::BeginFrame(std::string* error, Platform::GpuSurface* present) {
    Impl& impl = *impl_;
    if (impl.frameOpen) {
        if (error != nullptr) *error = "BeginFrame: a frame is already open";
        return nullptr;
    }
    impl.frameOpen = true;
    impl.present = present;
    impl.failure.clear();
    impl.scratchUsed = impl.readUsed = 0;
    impl.ReleaseRetired();
    // Metal frees a command buffer's pool buffers in its completion handler (pool_flush as it completes); here the buffers
    // of the command buffers complete by now are free before the frame's first carve.
    impl.pool->Flush(impl.Completed(), false);
    impl.draws.clear();
    impl.frame->Reset();
    return impl.frame.get();
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext5flushEb
bool Context::Flush(FrameEnd end, std::string* error) {
    Impl& impl = *impl_;
    impl.pool->Flush(impl.Completed(), true);
    impl.frame->StopEncoders();
    if (impl.open != nullptr) {
        CommandSlot& slot = *impl.open;
        impl.open = nullptr;
        if (!impl.Check(vkEndCommandBuffer(impl.commands), "vkEndCommandBuffer", error)) return false;
        if (!impl.failure.empty()) {
            if (error != nullptr) *error = impl.failure;
            return false;
        }
        const std::uint64_t ordinal = impl.submitted + 1;
        if (impl.present != nullptr) {
            const VkCommandBuffer secondary = impl.commands;
            if (!impl.present->Render([secondary](VkCommandBuffer primary) { vkCmdExecuteCommands(primary, 1, &secondary); }, error,
                                      impl.timeline, ordinal))
                return false;
        } else {
            VkCommandBufferSubmitInfo command = Zeroed<VkCommandBufferSubmitInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO);
            command.commandBuffer = impl.commands;
            VkSemaphoreSubmitInfo signal = Zeroed<VkSemaphoreSubmitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO);
            signal.semaphore = impl.timeline;
            signal.value = ordinal;
            signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            VkSubmitInfo2 submit = Zeroed<VkSubmitInfo2>(VK_STRUCTURE_TYPE_SUBMIT_INFO_2);
            submit.commandBufferInfoCount = 1;
            submit.pCommandBufferInfos = &command;
            submit.signalSemaphoreInfoCount = 1;
            submit.pSignalSemaphoreInfos = &signal;
            if (!impl.Check(impl.gpu->Submit(submit, VK_NULL_HANDLE), "vkQueueSubmit2", error)) return false;
        }
        impl.submitted = ordinal;
        impl.pool->Submitted(ordinal);
        slot.ordinal = ordinal;
        ++impl.statistics.submits;
    }
    if (end == FrameEnd::Wait) return Wait(error);
    return true;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext13end_renderingEPKNS0_6GstateE
bool Context::EndFrame(FrameEnd end, std::string* error) {
    Impl& impl = *impl_;
    if (!impl.frameOpen) {
        if (error != nullptr) *error = "EndFrame: no frame is open";
        return false;
    }
    Frame& frame = *impl.frame;
    if (frame.current_ != nullptr && (frame.current_->state & kClearPending) != 0 && frame.current_ != frame.attached_)
        frame.PrepareDestination(0);
    // Every surface of a frame is kept by its caller between frames (decision 7): none is transient.
    assert(impl.transient.empty());
    impl.frameOpen = false;
    TrimPipelines();
    if (!impl.failure.empty()) {
        // The frame's commands are dropped: the slot is taken again by the next frame (its ordinal never advanced). A
        // surface the dropped commands would have cleared or drawn is not known to be clean.
        frame.StopEncoders();
        for (SurfaceRecord& record : impl.records) {
            if (record.lastOrdinal > impl.submitted) record.surface.state &= ~std::uint32_t {kClean};
            if (record.laidOut > impl.submitted) record.laidOut = 0;
        }
        if (impl.open != nullptr) vkEndCommandBuffer(impl.commands);
        impl.open = nullptr;
        impl.pool->Unread(impl.submitted);
        if (error != nullptr) *error = impl.failure;
        impl.present = nullptr;
        frame.Reset();
        return false;
    }
    if (impl.open == nullptr) impl.pool->Unread(impl.submitted);
    const bool flushed = Flush(end, error);
    impl.present = nullptr;
    frame.Reset();
    return flushed;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext6finishEv
bool Context::Wait(std::string* error) {
    Impl& impl = *impl_;
    if (impl.submitted == 0) return true;
    VkSemaphoreWaitInfo wait = Zeroed<VkSemaphoreWaitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO);
    wait.semaphoreCount = 1;
    wait.pSemaphores = &impl.timeline;
    wait.pValues = &impl.submitted;
    Timing::Scope timing("draw.submitWait");
    return impl.Check(vkWaitSemaphores(impl.device, &wait, std::numeric_limits<std::uint64_t>::max()), "vkWaitSemaphores", error);
}

//@own: the timeline waited for until `ordinal` (at once when it has, or for 0)
bool Context::WaitFor(std::uint64_t ordinal, std::string* error) {
    Impl& impl = *impl_;
    if (ordinal == 0) return true;
    ordinal = std::min(ordinal, impl.submitted);
    VkSemaphoreWaitInfo wait = Zeroed<VkSemaphoreWaitInfo>(VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO);
    wait.semaphoreCount = 1;
    wait.pSemaphores = &impl.timeline;
    wait.pValues = &ordinal;
    return impl.Check(vkWaitSemaphores(impl.device, &wait, std::numeric_limits<std::uint64_t>::max()), "vkWaitSemaphores", error);
}

//@own: the last command buffer's ordinal
std::uint64_t Context::Submitted() const {
    return impl_->submitted;
}

//@own: a read range's bytes after Wait
std::span<const std::byte> Context::Read(const BufferRange& read) {
    Impl& impl = *impl_;
    if (read.arena != Arena::Read) return {};
    const auto it = impl.arenaBuffers.find(read.buffer);
    if (it == impl.arenaBuffers.end() || read.offset + read.size > it->second.capacity) return {};
    if ((it->second.flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) == 0) {
        VkMappedMemoryRange range = Zeroed<VkMappedMemoryRange>(VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE);
        range.memory = it->second.memory;
        range.offset = 0;
        range.size = VK_WHOLE_SIZE;
        if (vkInvalidateMappedMemoryRanges(impl.device, 1, &range) != VK_SUCCESS) return {};
    }
    return {it->second.bytes + read.offset, read.size};
}

//@own: tests and dumps: a level's rectangle as RGBA floats, flushed and waited for
bool Context::ReadBack(const Surface* surface, std::uint32_t level, const Bounds& region, std::vector<float>& rgba,
                       std::string* error) {
    Impl& impl = *impl_;
    if (surface == nullptr || level >= surface->levels) {
        if (error != nullptr) *error = "ReadBack: no such level";
        return false;
    }
    const std::int32_t levelWidth = std::max(1, surface->width >> level);
    const std::int32_t levelHeight = std::max(1, surface->height >> level);
    if (region.x < 0 || region.y < 0 || region.w < 0 || region.h < 0 || region.x + region.w > levelWidth ||
        region.y + region.h > levelHeight) {
        if (error != nullptr) *error = "ReadBack: the rectangle is outside the level";
        return false;
    }
    if (region.w == 0 || region.h == 0) {
        rgba.clear();
        return true;
    }
    const bool inside = impl.frameOpen;
    Frame* frame = inside ? impl.frame.get() : BeginFrame(error);
    if (frame == nullptr) return false;
    const std::uint64_t bytes = std::uint64_t {static_cast<std::uint32_t>(region.w)} * static_cast<std::uint32_t>(region.h) *
                                TexelBytesOf(surface->format);
    const std::optional<BufferRange> range = frame->Allocate(Arena::Read, bytes, 16);
    bool done = range.has_value() && frame->CopyFromSurface(surface, level, region, *range);
    if (!done && impl.failure.empty()) impl.failure = "ReadBack: no room in the Read arena";
    done = inside ? Flush(FrameEnd::Wait, error) && done : EndFrame(FrameEnd::Wait, error) && done;
    if (!done) {
        if (error != nullptr && error->empty()) *error = impl.failure;
        return false;
    }
    const std::span<const std::byte> texels = Read(*range);
    rgba.resize(std::size_t {static_cast<std::uint32_t>(region.w)} * static_cast<std::uint32_t>(region.h) * 4);
    LoadTexels(surface->format, reinterpret_cast<const unsigned char*>(texels.data()), rgba);
    return true;
}

//@own: device-local bytes written once (decode tables, the powf exceptions)
std::optional<BufferRange> Context::CreateConstant(std::span<const std::byte> bytes, std::string* error) {
    Impl& impl = *impl_;
    if (bytes.empty() || impl.frameOpen) {
        if (error != nullptr) *error = bytes.empty() ? "CreateConstant: no bytes" : "CreateConstant: a frame is open";
        return std::nullopt;
    }
    constexpr VkMemoryPropertyFlags kDevice[1] = {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT};
    constexpr VkMemoryPropertyFlags kHost[1] = {VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT};
    const std::optional<std::uint32_t> id = impl.MakeArenaBuffer(
        bytes.size(), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT, kDevice,
        error);
    if (!id) return std::nullopt;
    const std::optional<std::uint32_t> staging = impl.MakeArenaBuffer(bytes.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, kHost, error);
    if (!staging) {
        impl.DestroyArenaBuffer(*id);
        return std::nullopt;
    }
    std::memcpy(impl.arenaBuffers.at(*staging).bytes, bytes.data(), bytes.size());
    // Its own command buffer, submitted and waited for: the bytes are the GPU's before any frame reads them.
    bool done = StartCommandBuffer(error);
    if (done) {
        const VkBufferCopy copy {0, 0, bytes.size()};
        vkCmdCopyBuffer(impl.commands, impl.arenaBuffers.at(*staging).buffer, impl.arenaBuffers.at(*id).buffer, 1, &copy);
        impl.FullBarrier();
        done = Flush(FrameEnd::Wait, error);
    }
    impl.DestroyArenaBuffer(*staging);
    if (!done) {
        impl.DestroyArenaBuffer(*id);
        return std::nullopt;
    }
    return BufferRange {Arena::Constant, *id, 0, bytes.size()};
}

//@own: a constant's buffer retired as an outgrown arena buffer is
void Context::ReleaseConstant(const BufferRange& constant) {
    if (constant.arena == Arena::Constant) impl_->retired.push_back(constant.buffer);
}

//@own: each pixel stored as the format's texel and read back, as Upload and ReadBack do
void Context::AsStored(PixelFormat format, std::span<float> rgba) {
    if (format == PixelFormat::Bgra8Unorm) {
        for (float& v : rgba) {
            float c = v != v ? 0.0f : v;
            c = c < 0.0f ? 0.0f : c;
            c = 1.0f < c ? 1.0f : c;
            v = RoundToEven(c * 255.0f) / 255.0f;
        }
        return;
    }
    unsigned char texel[8];
    for (std::size_t i = 0; i + 4 <= rgba.size(); i += 4) {
        StoreTexels(format, rgba.subspan(i, 4), texel);
        LoadTexels(format, texel, rgba.subspan(i, 4));
    }
}

//@own: texels of a format read as RGBA floats, as ReadBack reads them
void Context::FromTexels(PixelFormat format, std::span<const std::uint8_t> texels, std::span<float> rgba) {
    if (texels.size() < rgba.size() / 4 * TexelBytesOf(format)) return;
    LoadTexels(format, texels.data(), rgba);
}

//@own: the property flags of the Read arena's memory
std::uint32_t Context::ReadMemoryFlags() const {
    return impl_->readFlags;
}

//@own: accessors
const std::vector<DrawRecord>& Context::Draws() const {
    return impl_->draws;
}

//@own: the draws recorded so far forgotten
void Context::ClearDraws() {
    impl_->draws.clear();
}

//@own: inside a dynamic-rendering pass, the colour attachment's writes made visible to the next draw's input attachment reads of the same pixel (a by-region dependency, the only kind local read allows in a pass)
void Context::Impl::LocalReadBarrier() {
    VkMemoryBarrier2 barrier = Zeroed<VkMemoryBarrier2>(VK_STRUCTURE_TYPE_MEMORY_BARRIER_2);
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_INPUT_ATTACHMENT_READ_BIT;
    VkDependencyInfo dependency = Zeroed<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    dependency.dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
}

//@own: a shader module per embedded kernel
VkShaderModule Context::Impl::Module(std::span<const std::uint32_t> words) {
    const auto it = modules.find(words.data());
    if (it != modules.end()) return it->second;
    VkShaderModuleCreateInfo info = Zeroed<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
    info.codeSize = words.size() * sizeof(std::uint32_t);
    info.pCode = words.data();
    VkShaderModule module = VK_NULL_HANDLE;
    if (!Fail(vkCreateShaderModule(device, &info, nullptr, &module), "vkCreateShaderModule")) return VK_NULL_HANDLE;
    modules[words.data()] = module;
    return module;
}

//@own: a descriptor set layout and pipeline layout per binding list
const PipelineLayout* Context::Impl::LayoutOf(std::span<const KernelBinding> bindings) {
    const auto it = layouts.find(bindings.data());
    if (it != layouts.end()) return &it->second;
    std::vector<VkDescriptorSetLayoutBinding> entries;
    for (const KernelBinding& binding : bindings) {
        VkDescriptorSetLayoutBinding entry {};
        entry.binding = binding.binding;
        entry.descriptorCount = 1;
        entry.stageFlags = binding.vertex ? VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT;
        entry.descriptorType = binding.kind == BindingKind::StorageBuffer          ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER
                               : binding.kind == BindingKind::CombinedImageSampler ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER
                               : binding.kind == BindingKind::SampledImage         ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                               : binding.kind == BindingKind::InputAttachment      ? VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT
                                                                                   : VK_DESCRIPTOR_TYPE_SAMPLER;
        entries.push_back(entry);
    }
    VkDescriptorSetLayoutCreateInfo setInfo = Zeroed<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    setInfo.bindingCount = static_cast<std::uint32_t>(entries.size());
    setInfo.pBindings = entries.data();
    PipelineLayout result;
    if (!Fail(vkCreateDescriptorSetLayout(device, &setInfo, nullptr, &result.set), "vkCreateDescriptorSetLayout")) return nullptr;
    VkPipelineLayoutCreateInfo layoutInfo = Zeroed<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
    layoutInfo.setLayoutCount = 1;
    layoutInfo.pSetLayouts = &result.set;
    if (!Fail(vkCreatePipelineLayout(device, &layoutInfo, nullptr, &result.layout), "vkCreatePipelineLayout")) {
        vkDestroyDescriptorSetLayout(device, result.set, nullptr);
        return nullptr;
    }
    return &(layouts[bindings.data()] = result);
}

//@own: a sampled view of levels 0..levels-1, which a pass writing level `levels` of the same image may read
VkImageView Context::Impl::Above(SurfaceRecord& record, std::uint32_t levels) {
    if (levels == 0 || levels >= record.surface.levels) {
        if (failure.empty()) failure = "a surface sampled at the level it is drawn into";
        return VK_NULL_HANDLE;
    }
    if (record.above.size() < record.surface.levels) record.above.resize(record.surface.levels, VK_NULL_HANDLE);
    if (record.above[levels] != VK_NULL_HANDLE) return record.above[levels];
    VkImageViewCreateInfo info = Zeroed<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
    info.image = record.image;
    info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    info.format = VulkanFormatOf(record.surface.format);
    info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
    if (!Fail(vkCreateImageView(device, &info, nullptr, &record.above[levels]), "vkCreateImageView")) return VK_NULL_HANDLE;
    return record.above[levels];
}

//@own: a VkPipeline per PipelineSpec from the registry's modules, blend_function_info's factors as Vulkan's, made with the device's pipeline cache (D11, D12)
VkPipeline Context::Impl::PipelineOf(const PipelineSpec& spec, std::string* error) {
    Impl& impl = *this;
    const auto found = impl.pipelines.find(spec);
    if (found != impl.pipelines.end()) {
        found->second.lastUse = ++impl.pipelineClock;
        return found->second.pipeline;
    }
    const auto fail = [&](const std::string& why) -> VkPipeline {
        if (error != nullptr) *error = why;
        return VK_NULL_HANDLE;
    };
    const Kernel& kernel = KernelRegistry::Of(spec.kernel);
    if (kernel.vertex.empty() || kernel.fragment.empty())
        return fail("the vertex function of texture function " + std::to_string(kernel.textureFunction) + " is not ported");
    // sdf_gradient's modules are the blended ones: the fragment applies blend 42 (the backdrop-aware vibrant blend), or 43 and the plain ones.
    if (kernel.textureFunction == 61 && (spec.fragmentBlend == 42) != (kernel.blend == 0))
        return fail("texture function 61 under blend " + std::to_string(spec.fragmentBlend) + " is not drawn by this backend");
    const PipelineLayout* layout = impl.LayoutOf(kernel.bindings);
    const VkShaderModule vertex = impl.Module(kernel.vertex);
    const VkShaderModule fragment = impl.Module(kernel.fragment);
    if (layout == nullptr || vertex == VK_NULL_HANDLE || fragment == VK_NULL_HANDLE) return fail(impl.failure);

    // The glass background's C, R, E bits (constants 0, 1, 2).
    const VkBool32 bits[3] = {(spec.variant & 4) != 0, (spec.variant & 2) != 0, (spec.variant & 1) != 0};
    const VkSpecializationMapEntry entries[3] = {{0, 0, 4}, {1, 4, 4}, {2, 8, 4}};
    const VkSpecializationInfo variant {3, entries, sizeof bits, bits};
    // The uber function's constants 28 (the texture function), 47 (image 0's function) and 29 (the fragment's blend).
    const std::uint32_t uber[3] = {kernel.textureFunction, kernel.imageFunction, spec.fragmentBlend};
    const VkSpecializationMapEntry uberEntries[3] = {{28, 0, 4}, {47, 4, 4}, {29, 8, 4}};
    const VkSpecializationInfo uberSpecialization {3, uberEntries, sizeof uber, uber};
    // NarrowBlur.frag's constant 0: the width of texture functions 33..38 (7 + 4 a step).
    const std::uint32_t narrowWidth = 7u + 4u * static_cast<std::uint32_t>(kernel.textureFunction - 33);
    const VkSpecializationMapEntry narrowEntry {0, 0, 4};
    const VkSpecializationInfo narrow {1, &narrowEntry, sizeof narrowWidth, &narrowWidth};
    // The layer graph's uber function: 28 the texture function, 29 the fragment's blend, 32 the image count, 47 and 48 the
    // images' functions, from the Spec.
    const std::uint32_t uberFixed[5] = {spec.uberTexture, spec.fragmentBlend, spec.uberImages, spec.uberImage0, spec.uberImage1};
    const VkSpecializationMapEntry uberFixedEntries[5] = {{28, 0, 4}, {29, 4, 4}, {32, 8, 4}, {47, 12, 4}, {48, 16, 4}};
    const VkSpecializationInfo uberFixedSpecialization {5, uberFixedEntries, sizeof uberFixed, uberFixed};
    VkPipelineShaderStageCreateInfo stages[2] = {
        Zeroed<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO),
        Zeroed<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO)};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment;
    stages[1].pName = "main";
    switch (kernel.specialization) {
    case KernelSpecialization::Uber: stages[1].pSpecializationInfo = &uberSpecialization; break;
    case KernelSpecialization::GlassVariant: stages[1].pSpecializationInfo = &variant; break;
    case KernelSpecialization::NarrowWidth: stages[1].pSpecializationInfo = &narrow; break;
    case KernelSpecialization::UberFixed: stages[1].pSpecializationInfo = &uberFixedSpecialization; break;
    case KernelSpecialization::None: break;
    }

    // The vertex: position float4 at 0, the first coordinates float2 at 16, the second at 24, the colour half4 at 32 (48 bytes
    // a vertex; vertex_layout_info's layout 0).
    const VkVertexInputBindingDescription vertexBinding {0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attributes[4] = {{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
                                                             {1, 0, VK_FORMAT_R32G32_SFLOAT, 16},
                                                             {2, 0, VK_FORMAT_R32G32_SFLOAT, 24},
                                                             {3, 0, VK_FORMAT_R16G16B16A16_SFLOAT, 32}};
    VkPipelineVertexInputStateCreateInfo vertexInput =
        Zeroed<VkPipelineVertexInputStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &vertexBinding;
    vertexInput.vertexAttributeDescriptionCount = kernel.vertexAttributes;
    vertexInput.pVertexAttributeDescriptions = attributes;
    VkPipelineInputAssemblyStateCreateInfo assembly =
        Zeroed<VkPipelineInputAssemblyStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewportState =
        Zeroed<VkPipelineViewportStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster =
        Zeroed<VkPipelineRasterizationStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample =
        Zeroed<VkPipelineMultisampleStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    const std::optional<BlendFunction> function = BlendFunctionOf(spec.blendFunction);
    if (!function) return fail("pipeline function " + std::to_string(spec.blendFunction) + " is not read");
    for (const std::uint8_t number : {function->colorOperation, function->alphaOperation})
        if (number > 4) return fail("blend operation " + std::to_string(number) + " has no Vulkan operation here");
    for (const std::uint8_t number : {function->sourceColor, function->destinationColor, function->sourceAlpha, function->destinationAlpha})
        if (number > 10) return fail("blend factor " + std::to_string(number) + " has no Vulkan factor here");
    // MTLBlendOperation and MTLBlendFactor numbers as Vulkan's.
    const auto operation = [](std::uint8_t o) {
        switch (o) {
        case 1: return VK_BLEND_OP_SUBTRACT;
        case 2: return VK_BLEND_OP_REVERSE_SUBTRACT;
        case 3: return VK_BLEND_OP_MIN;
        case 4: return VK_BLEND_OP_MAX;
        default: return VK_BLEND_OP_ADD;   // 0
        }
    };
    const auto factor = [](std::uint8_t f) {
        switch (f) {
        case 0: return VK_BLEND_FACTOR_ZERO;
        case 1: return VK_BLEND_FACTOR_ONE;
        case 2: return VK_BLEND_FACTOR_SRC_COLOR;
        case 3: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR;
        case 4: return VK_BLEND_FACTOR_SRC_ALPHA;
        case 5: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
        case 6: return VK_BLEND_FACTOR_DST_COLOR;
        case 7: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR;
        case 8: return VK_BLEND_FACTOR_DST_ALPHA;
        case 9: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA;
        default: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE;
        }
    };
    VkPipelineColorBlendAttachmentState blendAttachment {};
    blendAttachment.colorWriteMask = function->writeMask;
    if (function->enabled) {
        blendAttachment.blendEnable = VK_TRUE;
        blendAttachment.colorBlendOp = operation(function->colorOperation);
        blendAttachment.alphaBlendOp = operation(function->alphaOperation);
        blendAttachment.srcColorBlendFactor = factor(function->sourceColor);
        blendAttachment.dstColorBlendFactor = factor(function->destinationColor);
        blendAttachment.srcAlphaBlendFactor = factor(function->sourceAlpha);
        blendAttachment.dstAlphaBlendFactor = factor(function->destinationAlpha);
    }
    // A pass with a borrowed attachment binds it as its second attachment, which the draw writes back as it reads it, under
    // the same blend state (the device's independentBlend is not asked for).
    const bool borrowed = spec.attachments == 2;
    const VkPipelineColorBlendAttachmentState blendAttachments[2] = {blendAttachment, blendAttachment};
    const VkFormat formats[2] = {VulkanFormatOf(static_cast<PixelFormat>(spec.targetFormat)), VK_FORMAT_R16G16B16A16_SFLOAT};
    VkPipelineColorBlendStateCreateInfo blend = Zeroed<VkPipelineColorBlendStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
    blend.attachmentCount = borrowed ? 2 : 1;
    blend.pAttachments = blendAttachments;
    const VkDynamicState dynamics[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic = Zeroed<VkPipelineDynamicStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO);
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamics;
    VkPipelineRenderingCreateInfo rendering = Zeroed<VkPipelineRenderingCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO);
    rendering.colorAttachmentCount = borrowed ? 2 : 1;
    rendering.pColorAttachmentFormats = formats;
    VkGraphicsPipelineCreateInfo info = Zeroed<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
    info.pNext = &rendering;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertexInput;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewportState;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = layout->layout;
    VkPipeline pipeline = VK_NULL_HANDLE;
    if (!impl.Check(vkCreateGraphicsPipelines(impl.device, impl.gpu->PipelineCache(), 1, &info, nullptr, &pipeline),
                    "vkCreateGraphicsPipelines", error))
        return VK_NULL_HANDLE;
    impl.gpu->RequestPipelineCacheSave();   // kept on disk soon, not only when the device is destroyed
    impl.pipelines[spec] = {pipeline, ++impl.pipelineClock};
    return pipeline;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext13end_renderingEPKNS0_6GstateE
void Context::TrimPipelines() {
    Impl& impl = *impl_;
    const std::uint64_t completed = impl.Completed();
    std::erase_if(impl.doomedPipelines, [&](const std::pair<VkPipeline, std::uint64_t>& doomed) {
        if (doomed.second > completed) return false;
        vkDestroyPipeline(impl.device, doomed.first, nullptr);
        return true;
    });
    constexpr std::size_t kPipelineLimit = 1000;
    while (impl.pipelines.size() > kPipelineLimit) {
        auto oldest = impl.pipelines.begin();
        for (auto it = impl.pipelines.begin(); it != impl.pipelines.end(); ++it)
            if (it->second.lastUse < oldest->second.lastUse) oldest = it;
        // The frame's command buffer, submitted next, may draw with it.
        impl.doomedPipelines.emplace_back(oldest->second.pipeline, impl.submitted + 1);
        impl.pipelines.erase(oldest);
    }
}

} // namespace Glassier::Render


namespace Glassier::Render {

//@re D QuartzCore __ZN2CA3OGL12MetalContext9new_imageEv
Texture* Context::CreateTexture(const TextureDescription& description, std::string* error) {
    if (description.levels < 1 || description.width <= 0 || description.height <= 0 || VulkanFormatOf(description.format) == VK_FORMAT_UNDEFINED) {
        if (error != nullptr) *error = "CreateTexture: no size or no format";
        return nullptr;
    }
    Impl& impl = *impl_;
    // new_image: the record zeroed; its texture is made by the first upload (update_image).
    Texture& texture = impl.textures.emplace_back();
    texture.self = std::prev(impl.textures.end());
    texture.description = description;
    return &texture;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext12update_imageEPNS0_10MetalImageEPNS_6Render5ImageEjPKc
bool Context::UpdateTexture(Texture* texture, std::span<const std::byte> texels, std::uint32_t seed, std::string* error) {
    if (texture == nullptr) {
        if (error != nullptr) *error = "UpdateTexture: no texture";
        return false;
    }
    return Upload(texture, {0, 0, texture->description.width, texture->description.height}, texels, seed, error);
}

//@own: a region upload Metal does not have (T4): Vulkan has one, and it changes no pixel
bool Context::UpdateTextureRegion(Texture* texture, const Bounds& region, std::span<const std::byte> texels, std::uint32_t seed,
                                  std::string* error) {
    if (texture == nullptr || !texture->uploaded) {
        if (error != nullptr) *error = "UpdateTextureRegion: no texture, or one never uploaded whole";
        return false;
    }
    return Upload(texture, region, texels, seed, error);
}

//@own: the texture's image made when it has none (update_image's newTextureWithDescriptor:): the levels it supplies, or the whole chain for a texture asked for the trilinear filter first
bool Context::MakeTextureImage(Texture* texture, std::string* error) {
    Impl& impl = *impl_;
    const TextureDescription& d = texture->description;
    if (texture->record != nullptr) return true;
    std::uint32_t chain = d.levels;
    if (d.levels == 1 && texture->mipmapped) {
        for (int size = std::max(d.width, d.height); size > 1; size >>= 1) ++chain;
    }
    SurfaceRecord& record = impl.records.emplace_back();
    record.self = std::prev(impl.records.end());
    impl.recordOf[&record.surface] = &record;
    Surface& s = record.surface;
    s.bounds = {0, 0, d.width, d.height};
    s.width = s.extent_w = s.usedWidth = d.width;
    s.height = s.extent_h = s.usedHeight = d.height;
    s.format = d.format;
    s.levels = chain;
    s.marks = kNeverRecycled;
    s.state = kBindable | (BytesPerPixel(d.format) << 16);
    record.references = 1;
    record.name = "com.apple.coreanimation.Image";
    record.encodes = d.encodes;
    if (!MakeImage(&s, error)) {
        impl.DestroyRecord(record);
        return false;
    }
    texture->record = &record;
    return true;
}

//NOT VERIFIED: the downsampling filter of generateMipmapsForTexture is the driver's, not in the corpus, CG Mip levels
//@own: the bytes of a rectangle staged and copied into the texture's image, made first when it has none (update_image's newTextureWithDescriptor:); nothing when the seed is the one uploaded last (record+16)
bool Context::Upload(Texture* texture, const Bounds& region, std::span<const std::byte> texels, std::uint32_t seed, std::string* error) {
    Impl& impl = *impl_;
    const TextureDescription& d = texture->description;
    if (texture->uploaded && texture->seed == seed) return true;
    // The levels an image supplies come one after the other (CG §Mip levels); a texture asked for the trilinear filter before its
    // first upload makes its chain from level 0 (generate_mipmaps_for_texture).
    const bool whole = region.x == 0 && region.y == 0 && region.w == d.width && region.h == d.height;
    const std::uint32_t supplied = d.levels;
    std::size_t expected = std::size_t {static_cast<std::uint32_t>(region.w)} * static_cast<std::uint32_t>(region.h) * TexelBytesOf(d.format);
    if (supplied > 1 && whole) {
        expected = 0;
        for (std::uint32_t level = 0; level < supplied; ++level)
            expected += std::size_t {static_cast<std::uint32_t>(std::max(1, d.width >> level))} *
                        static_cast<std::uint32_t>(std::max(1, d.height >> level)) * TexelBytesOf(d.format);
    }
    if (region.x < 0 || region.y < 0 || region.w <= 0 || region.h <= 0 || region.x + region.w > d.width || region.y + region.h > d.height ||
        texels.size() != expected) {
        if (error != nullptr) *error = "UpdateTexture: the rectangle or the bytes do not fit the texture";
        return false;
    }
    if (!MakeTextureImage(texture, error)) return false;
    const bool inside = impl.frameOpen;
    Frame* frame = inside ? impl.frame.get() : BeginFrame(error);
    if (frame == nullptr) return false;
    bool done = true;
    std::size_t offset = 0;
    Surface& image = texture->record->surface;
    // A supplied chain uploads every level; else the rectangle of level 0, and the levels after it are generated.
    const std::uint32_t uploads = supplied > 1 && whole ? supplied : 1;
    for (std::uint32_t level = 0; level < uploads && done; ++level) {
        const Bounds part = uploads > 1 ? Bounds {0, 0, std::max(1, d.width >> level), std::max(1, d.height >> level)} : region;
        const std::size_t size = std::size_t {static_cast<std::uint32_t>(part.w)} * static_cast<std::uint32_t>(part.h) * TexelBytesOf(d.format);
        const std::optional<BufferRange> range = frame->Allocate(Arena::Staging, size, 16);
        done = range.has_value();
        if (!done) break;
        std::memcpy(frame->Bytes(*range).data(), texels.data() + offset, size);
        offset += size;
        done = frame->CopyToSurface(*range, &image, part, level);
    }
    if (done && uploads == 1 && image.levels > 1) done = frame->GenerateMipmaps(&image);
    if (!done && impl.failure.empty()) impl.failure = "UpdateTexture: the buffer pool could not make a buffer";
    if (!inside) done = EndFrame(FrameEnd::Submit, error) && done;
    if (!done) {
        if (error != nullptr && error->empty()) *error = impl.failure;
        return false;
    }
    texture->uploaded = true;
    texture->seed = seed;
    return true;
}

// `convert` records the way from the surface's pixels to the texels; none takes them as they are.
//@own: a texture's image from a surface D3D11 wrote, in a frame submitted through that surface (its fence orders the two)
bool Context::TakeSurface(Texture* texture, Platform::GpuSurface& from,
                          const std::function<bool(Frame&, const BufferRange&, const BufferRange&)>& convert, std::string* error) {
    Impl& impl = *impl_;
    if (texture == nullptr || impl.frameOpen || texture->description.width != from.Width() || texture->description.height != from.Height() ||
        texture->description.format != PixelFormat::Bgra8Unorm || texture->description.levels != 1) {
        if (error != nullptr) *error = "UpdateTextureFrom: no texture, a frame is open, or the surface is not the texture's size";
        return false;
    }
    Frame* frame = BeginFrame(error, &from);
    if (frame == nullptr) return false;
    const auto converted = [&] {
        const std::size_t pixels = std::size_t {static_cast<std::uint32_t>(from.Width())} * static_cast<std::uint32_t>(from.Height());
        const std::size_t size = from.Format() == VK_FORMAT_R16G16B16A16_SFLOAT ? 8 : 4;
        const std::optional<BufferRange> given = frame->Allocate(Arena::Scratch, pixels * size, 256), texels = frame->Allocate(Arena::Scratch, pixels * 4, 256);
        return given && texels && frame->CopyFromPresent(*given) && convert(*frame, *given, *texels) &&
               frame->CopyToSurface(*texels, &texture->record->surface, {0, 0, from.Width(), from.Height()});
    };
    const bool done = MakeTextureImage(texture, error) &&
                      (convert ? converted() : frame->CopyFromPresent(&texture->record->surface));
    if (!EndFrame(FrameEnd::Submit, error) || !done) {
        if (error != nullptr && error->empty()) *error = impl.failure;
        return false;
    }
    texture->uploaded = true;
    ++texture->seed;
    return true;
}

namespace {

//@own: linear halves encoded by ScreenTexels, a dispatch for as many pixels as one takes
bool EncodeScreen(Frame& frame, const BufferRange& halves, const BufferRange& texels, std::size_t pixels, double white) {
    const BufferRange buffers[2] = {halves, texels};
    constexpr std::size_t kDispatchPixels = std::size_t {64} * 65535;
    for (std::size_t first = 0; first < pixels; first += kDispatchPixels) {
        const struct {
            std::uint32_t first, count;
            float white;
        } constants {static_cast<std::uint32_t>(first), static_cast<std::uint32_t>(pixels), static_cast<float>(white)};
        const std::size_t count = std::min(kDispatchPixels, pixels - first);
        if (!frame.Dispatch(*KernelRegistry::Find("ScreenTexels"), buffers, std::as_bytes(std::span {&constants, 1}), static_cast<std::uint32_t>((count + 63) / 64), 1)) return false;
    }
    return true;
}

} // namespace

//@own: linear halves encoded by ScreenTexels, or the bytes as they are
bool Context::UpdateTextureFrom(Texture* texture, Platform::GpuSurface& from, double white, std::string* error) {
    const auto encode = [&](Frame& frame, const BufferRange& halves, const BufferRange& texels) {
        return EncodeScreen(frame, halves, texels, std::size_t {static_cast<std::uint32_t>(from.Width())} * static_cast<std::uint32_t>(from.Height()), white);
    };
    if (from.Format() == VK_FORMAT_B8G8R8A8_UNORM) return TakeSurface(texture, from, {}, error);
    if (from.Format() == VK_FORMAT_R16G16B16A16_SFLOAT) return TakeSurface(texture, from, encode, error);
    if (error != nullptr) *error = "UpdateTextureFrom: a surface of ten bits a channel needs a kernel";
    return false;
}

//@own: a rectangle's texels taken only where TexelChanges finds one that differs
bool Context::UpdateTextureFrom(Texture* texture, Platform::GpuSurface& from, double white, const Bounds& part, std::vector<Bounds>* changed, std::string* error) {
    Impl& impl = *impl_;
    if (texture != nullptr && !texture->uploaded) {
        *changed = {{0, 0, from.Width(), from.Height()}};
        return UpdateTextureFrom(texture, from, white, error);
    }
    const bool halves = from.Format() == VK_FORMAT_R16G16B16A16_SFLOAT;
    if (texture == nullptr || impl.frameOpen || texture->description.width != from.Width() || texture->description.height != from.Height() || part.w <= 0 || part.h <= 0 ||
        (!halves && from.Format() != VK_FORMAT_B8G8R8A8_UNORM)) {
        if (error != nullptr) *error = "UpdateTextureFrom: no texture, a frame is open, no rectangle, or the surface is not the texture's";
        return false;
    }
    Frame* frame = BeginFrame(error, &from);
    if (frame == nullptr) return false;
    const std::size_t pixels = std::size_t {static_cast<std::uint32_t>(part.w)} * static_cast<std::uint32_t>(part.h);
    const std::uint32_t arguments[2] = {static_cast<std::uint32_t>(part.w), static_cast<std::uint32_t>(part.h)};
    const std::optional<BufferRange> texels = frame->Allocate(Arena::Scratch, pixels * 4, 256), before = frame->Allocate(Arena::Scratch, pixels * 4, 256);
    const std::optional<BufferRange> given = halves ? frame->Allocate(Arena::Scratch, pixels * 8, 256) : texels;
    const std::optional<BufferRange> spans = frame->Allocate(Arena::Read, std::size_t {arguments[1]} * sizeof(RowChanges), 16);
    bool done = texels && before && given && spans && frame->CopyFromPresent(*given, part) && (!halves || EncodeScreen(*frame, *given, *texels, pixels, white)) &&
                frame->CopyFromSurface(&texture->record->surface, 0, part, *before);
    if (done) {
        const BufferRange buffers[3] = {*texels, *before, *spans};
        done = frame->Dispatch(*KernelRegistry::Find("TexelChanges"), buffers, std::as_bytes(std::span {arguments}), (arguments[1] + 63) / 64, 1) &&
               frame->CopyToSurface(*texels, &texture->record->surface, part);
    }
    if (!EndFrame(FrameEnd::Wait, error) || !done) {
        if (error != nullptr && error->empty()) *error = impl.failure;
        return false;
    }
    const std::span<const std::byte> answer = Read(*spans);
    std::vector<RowChanges> rows(arguments[1]);
    std::memcpy(rows.data(), answer.data(), rows.size() * sizeof(RowChanges));
    *changed = ChangedParts(rows, arguments[0]);
    for (Bounds& b : *changed) b.x += part.x, b.y += part.y;
    if (!changed->empty()) ++texture->seed;
    return true;
}

//@own: the pixels through the program's kernel
bool Context::UpdateTextureFrom(Texture* texture, Platform::GpuSurface& from, KernelId kernel, std::span<const std::byte> constants, std::uint32_t groupsX,
                                std::uint32_t groupsY, std::string* error) {
    const auto run = [&](Frame& frame, const BufferRange& given, const BufferRange& texels) {
        const BufferRange buffers[2] = {given, texels};
        return frame.Dispatch(kernel, buffers, constants, groupsX, groupsY);
    };
    return TakeSurface(texture, from, run, error);
}

//@own: the texture's image as a surface, for a test or a read back
const Surface* Context::ImageOf(const Texture* texture) const {
    return texture != nullptr && texture->record != nullptr ? &texture->record->surface : nullptr;
}

//@own: accessor
Surface* Context::SurfaceOf(Texture* texture) const { return texture != nullptr && texture->record != nullptr && texture->uploaded ? &texture->record->surface : nullptr; }

//@own: Core Animation makes the image again for every draw; the texels are the same while the texture's and the scales are
DownsampledImage Context::SmallerOf(Texture* texture, double scaleX, double scaleY) {
    std::vector<SmallerImage>& kept = texture->smaller;
    const auto at = std::ranges::find_if(kept, [&](const SmallerImage& s) {
        return s.scaleX == scaleX && s.scaleY == scaleY && s.texels == texture->seed;
    });
    if (at == kept.end()) return {};
    at->seed = impl_->seed;
    std::rotate(kept.begin(), at, at + 1);
    return kept.front().image;
}

//@own: as SmallerOf; what was made from other texels, and the least recently asked for past the most, let go
void Context::KeepSmaller(Texture* texture, double scaleX, double scaleY, const DownsampledImage& image) {
    std::vector<SmallerImage>& kept = texture->smaller;
    kept.insert(kept.begin(), {scaleX, scaleY, image, texture->seed, impl_->seed});
    while (kept.size() > kSmallerKept) {
        ReleaseSurface(kept.back().image.surface);
        kept.pop_back();
    }
}

//@own: the smaller images of a texture that no frame asked for lately (a cache item's age, Collect), or that its texels left behind
void Context::DropSmaller(Texture& texture, bool all) {
    std::erase_if(texture.smaller, [&](const SmallerImage& s) {
        const bool drop = all || s.texels != texture.seed || impl_->seed - s.seed > 29;
        if (drop) ReleaseSurface(s.image.surface);
        return drop;
    });
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext12delete_imageEPNS0_5ImageE
void Context::ReleaseTexture(Texture* texture) {
    if (texture == nullptr) return;
    Impl& impl = *impl_;
    DropSmaller(*texture, true);
    // The image waits for the command buffers that used it (T7), as a finalized surface does.
    if (texture->record != nullptr) {
        impl.frame->ForgetSurface(&texture->record->surface);
        FinalizeSurface(&texture->record->surface);
    }
    impl.textures.erase(texture->self);
}

} // namespace Glassier::Render
