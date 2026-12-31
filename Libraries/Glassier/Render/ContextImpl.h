#pragma once

// The Vulkan side of Render::Context, private to the render module.

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/GpuSurface.h>
#include "Render/BufferPool.h"
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>
#include <Glassier/Render/Kernel.h>
#include "Render/MemoryRanges.h"

#include <cstdint>
#include <list>
#include <map>
#include <optional>
#include <span>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Glassier::Render {

// Metal's pixel formats the surfaces take, as Vulkan's; VK_FORMAT_UNDEFINED for another.
VkFormat VulkanFormatOf(PixelFormat format);

// C15: a surface kept between frames, found by the first word of its id.
class CacheItem {
public:
    CacheId id;
    Surface* surface = nullptr;
    Bounds rect {-0x40000000, -0x40000000, 0x7FFFFFFF, 0x7FFFFFFF};   // +28: CA::RectTraits<int>::infinity, then its source's domain
    std::uint32_t seed = 0;   // Context+676 at its last fetch
};

// A block of device-local memory the surfaces' images are bound into (C12).
struct MemoryBlock {
    VkDeviceMemory memory = VK_NULL_HANDLE;
    std::uint32_t type = 0;
    MemoryRanges ranges {0};
};

// Which of the context's lists a surface record is on.
enum class SurfaceList : std::uint8_t { None, Transient, Persistent, Recycle };

// A surface and its Vulkan side: its image in a range of a block, the views over the whole image and one per level, and the
// ordinal of the last command buffer that used it.
struct SurfaceRecord {
    Surface surface;
    std::uint32_t references = 0;   // +0; in the recycle list, the collects left to live
    std::string name;
    SurfaceList list = SurfaceList::None;
    VkImage image = VK_NULL_HANDLE;
    MemoryBlock* block = nullptr;
    VkDeviceSize offset = 0, size = 0;
    VkImageView whole = VK_NULL_HANDLE;
    bool encodes = false;                      // TextureDescription's
    VkImageView encoding = VK_NULL_HANDLE;   // such an image's, as sRGB
    std::vector<VkImageView> attachments;
    std::vector<VkImageView> above;   // [n]: a sampled view of levels 0..n-1, for a pass that writes level n
    std::uint64_t laidOut = 0;   // the command buffer that moved it from VK_IMAGE_LAYOUT_UNDEFINED to GENERAL; 0 for none
    std::uint64_t lastOrdinal = 0;
    std::list<SurfaceRecord>::iterator self;
};

// A texture made smaller, kept between frames (Context::KeepSmaller).
struct SmallerImage {
    double scaleX = 1.0, scaleY = 1.0;
    DownsampledImage image;
    std::uint32_t texels = 0;   // the texture's seed it was made from
    std::uint32_t seed = 0;     // Context+676 when it was last asked for
};

// An image record (T1, T3): its image is a surface record of its own, off the tracked lists, made at the first upload; the
// seed of the bytes uploaded last.
class Texture {
public:
    TextureDescription description;
    SurfaceRecord* record = nullptr;
    bool uploaded = false;
    bool mipmapped = false;   // the trilinear filter was bound before the first upload (update_image makes the levels)
    std::uint32_t seed = 0;
    std::vector<SmallerImage> smaller;   // the most recently asked for first
    std::list<Texture>::iterator self;
};

// A buffer of the pool: its Vulkan buffer and host-visible memory, mapped.
struct PoolBuffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    std::byte* bytes = nullptr;
};

// A buffer of the Scratch, Read or Constant arena (decision 4): host-mapped for Read, device-local for the others.
struct ArenaBuffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    std::byte* bytes = nullptr;
    std::uint64_t capacity = 0;
    std::uint32_t flags = 0;          // the memory's property flags
    std::uint64_t lastOrdinal = 0;    // the last command buffer that used it
};

// One command buffer of the ring (decision 5) and the descriptor pool its sets come from; taken again once its ordinal
// completed.
struct CommandSlot {
    VkCommandBuffer primary = VK_NULL_HANDLE, secondary = VK_NULL_HANDLE;
    std::vector<VkDescriptorPool> descriptors;   // one is made when those before it are full
    std::size_t pool = 0;                         // the one sets come from now
    std::uint64_t ordinal = 0;
};

// A descriptor set layout and pipeline layout per binding list of the registry.
struct PipelineLayout {
    VkDescriptorSetLayout set = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
};

// A graphics pipeline of a Spec and when it was last drawn with (end_rendering's least-recent trim).
struct PipelineEntry {
    VkPipeline pipeline = VK_NULL_HANDLE;
    std::uint64_t lastUse = 0;
};

// A compute kernel's pipeline: its storage buffers at the registry's bindings, its constants as push constants.
struct ComputePipeline {
    VkDescriptorSetLayout set = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
};

// A mesh program's pipeline (MeshContents): its buffers and textures, its constants pushed.
struct MeshPipeline {
    VkDescriptorSetLayout set = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
};

struct Context::Impl {
    std::shared_ptr<Platform::GpuDevice> gpu;
    VkDevice device = VK_NULL_HANDLE;
    std::uint32_t maxImageDimension = 0;
    PixelFormat destinationFormat = PixelFormat::Bgra8Unorm;   // Context+3832
    std::uint32_t seed = 0;                                     // Context+676
    std::uint64_t cacheLimit = 0xC000000;                       // Context+1000 after MetalContext::update

    VkSampler samplers[4] = {};
    VkSemaphore timeline = VK_NULL_HANDLE;
    std::uint64_t submitted = 0;   // the last ordinal submitted (Context+5040)

    std::unique_ptr<BufferPool> pool;
    std::map<std::uint32_t, PoolBuffer> poolBuffers;
    std::uint32_t nextBufferId = 1;

    std::list<SurfaceRecord> records;   // a list: every surface keeps its address
    std::list<Texture> textures;        // a list: every texture keeps its address
    std::unordered_map<const Surface*, SurfaceRecord*> recordOf;
    std::list<SurfaceRecord*> transient, persistent;   // Context+96, Context+104
    std::list<SurfaceRecord*> recycle;                 // Context+88, the last released first
    std::vector<SurfaceRecord*> doomed;                // finalized while a command buffer still uses the image
    std::list<MemoryBlock> blocks;

    std::list<CacheItem> cache;   // the most recently fetched first
    std::uint64_t cacheBytes = 0; // Context+992

    mutable Statistics statistics;

    VkDeviceSize storageAlignment = 256;   // minStorageBufferOffsetAlignment
    VkCommandPool commandPool = VK_NULL_HANDLE;
    std::list<CommandSlot> slots;
    CommandSlot* open = nullptr;            // the command buffer being recorded
    VkCommandBuffer commands = VK_NULL_HANDLE;   // its buffer the frame records into (the secondary in a present frame)
    std::unordered_map<std::uint32_t, ArenaBuffer> arenaBuffers;
    std::uint32_t scratch = 0, read = 0;    // the arenas' current buffers
    std::uint64_t scratchUsed = 0, readUsed = 0;
    std::vector<std::uint32_t> retired;     // arena buffers replaced by larger ones, released once completed
    std::uint32_t readFlags = 0;
    std::unordered_map<KernelId, ComputePipeline> compute;
    std::unordered_map<const void*, MeshPipeline> meshPipelines;   // by the fragment's words
    std::unique_ptr<Frame> frame;
    bool frameOpen = false;
    Platform::GpuSurface* present = nullptr;
    std::string failure;                    // the first failure of the frame
    std::uint32_t encoders = 0;             // Context+3896: the render encoders started
    std::unordered_map<const void*, VkShaderModule> modules;
    std::unordered_map<const void*, PipelineLayout> layouts;
    std::unordered_map<PipelineSpec, PipelineEntry, PipelineSpecHash> pipelines;
    std::uint64_t pipelineClock = 0;
    std::vector<std::pair<VkPipeline, std::uint64_t>> doomedPipelines;   // trimmed while a command buffer may use them
    std::vector<DrawRecord> draws;

    bool Check(VkResult result, const char* call, std::string* error);
    bool Fail(VkResult result, const char* call);
    // A set of the open command buffer, which gives it back when its slot is taken again; null, the failure kept, when there is none.
    VkDescriptorSet SetOf(VkDescriptorSetLayout layout);
    VkBuffer BufferOf(const BufferRange& range) const;
    void Used(const BufferRange& range);
    void Used(SurfaceRecord& record);
    std::optional<std::uint32_t> MakeArenaBuffer(std::uint64_t size, VkBufferUsageFlags usage,
                                                 std::span<const VkMemoryPropertyFlags> wanted, std::string* error);
    void DestroyArenaBuffer(std::uint32_t id);
    void ReleaseRetired();
    const ComputePipeline* PipelineOf(KernelId kernel);
    VkPipeline PipelineOf(const PipelineSpec& spec, std::string* error);
    void Barrier();
    void LocalReadBarrier();
    void FullBarrier();
    VkShaderModule Module(std::span<const std::uint32_t> words);
    const PipelineLayout* LayoutOf(std::span<const KernelBinding> bindings);
    VkImageView Above(SurfaceRecord& record, std::uint32_t levels);
    std::uint64_t Completed() const;
    void DestroyRecord(SurfaceRecord& record);
    void DestroyDoomed();
    std::uint64_t BytesOf(const Surface& surface) const;
    void DropCacheSurface(CacheItem& item, Context& context);
};

} // namespace Glassier::Render
