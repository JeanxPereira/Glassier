#pragma once

// The render context: CA::OGL::Context and MetalContext as one class over Vulkan (C1). It owns the surfaces, their recycle
// list and cache items, the buffer pool and the kernels' device objects (Glassier-Evidence Notes/QuartzCore/
// RenderContext26B131.md).

#include <Glassier/Render/Downsample.h>
#include <Glassier/Render/DrawRecord.h>
#include <Glassier/Render/PipelineSpec.h>
#include <Glassier/Render/Types.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Glassier::Platform {
class GpuDevice;
class GpuSurface;
}

namespace Glassier::Render {

class Contents;
class Frame;
class MeshContents;

// How a flush or a frame ends: waited for, or only submitted.
enum class FrameEnd : std::uint8_t { Wait, Submit };

class Context {
public:
    static std::unique_ptr<Context> Create(std::shared_ptr<Platform::GpuDevice> gpu, std::string* error);
    ~Context();
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;

    // Context+3832: the destination's pixel format, which the surface formats follow.
    PixelFormat DestinationFormat() const;
    void SetDestinationFormat(PixelFormat format);

    // A surface with one reference: a listed one the request matches, else a new one. Its texels are not cleared. Null and
    // *error for a side below 1 or above the device's limit; throws for a request stage 1 does not port.
    Surface* CreateSurface(const Bounds& bounds, std::uint32_t flags, const SurfaceProperties& properties, std::string_view name,
                           std::string* error);
    void RetainSurface(Surface* surface);
    // At the last reference the surface goes to the recycle list (4 collects, 40 when long-lived), or is finalized.
    void ReleaseSurface(Surface* surface);
    // Once per rendered update: the seed advances, the recycle list and the cache items age, the buffer pool takes back
    // what completed. With `all`, everything listed or cached is freed.
    void Collect(bool all = false);
    // Caches and recycle list emptied, the pool's buffers released.
    void Purge();

    // A surface kept between frames under a two-word id.
    // None for an id whose first word is 0. A new item's rectangle is the infinite one (CA::RectTraits<int>::infinity).
    CacheItem* CacheFetch(CacheId id);
    // The item's rectangle (+28): the infinite one until CacheNode::compute_dod stores its source's domain there; the infinite
    // one again after a fetch with another second word.
    Bounds& CacheRect(CacheItem* item);
    // The surface the item holds, none when it holds none (cache_get_surface's +48 without its checks).
    const Surface* CacheSurfaceOf(const CacheItem* item) const;
    void CacheSetSurface(CacheItem* item, Surface* surface);
    // The item's surface when `asked` lies inside its bounds; else none, and the surface dropped.
    Surface* CacheGetSurface(CacheItem* item, const Bounds& asked);

    // A contents texture: the record now, its image at the first upload. A description of more than one level takes the bytes of every level.
    Texture* CreateTexture(const TextureDescription& description, std::string* error);
    // The whole image uploaded, unless `seed` is the one uploaded last.
    bool UpdateTexture(Texture* texture, std::span<const std::byte> texels, std::uint32_t seed, std::string* error);
    bool UpdateTextureRegion(Texture* texture, const Bounds& region, std::span<const std::byte> texels, std::uint32_t seed,
                             std::string* error);
    // The whole image taken from a surface D3D11 wrote, of the texture's size, without its bytes passing through the CPU: sRGB bytes as they
    // are, or linear halves whose standard white is `white` encoded. Outside a frame.
    bool UpdateTextureFrom(Texture* texture, Platform::GpuSurface& from, double white, std::string* error);
    // A rectangle of it alone, compared with what the texture holds: `changed` is a few rectangles that hold the texels that are not the same (the whole at
    // first), none when all are, and the texture then stays as it was. The GPU's answer is waited for.
    bool UpdateTextureFrom(Texture* texture, Platform::GpuSurface& from, double white, const Bounds& part, std::vector<Bounds>* changed, std::string* error);
    // The same through a compute kernel of the program's, as Contents::Compute runs one: the surface's pixels as it holds them (rows of
    // the width, four halves in two words or one word) at its binding 0, its texel words (BGRA8, one per pixel) at binding 1.
    bool UpdateTextureFrom(Texture* texture, Platform::GpuSurface& from, KernelId kernel, std::span<const std::byte> constants, std::uint32_t groupsX,
                           std::uint32_t groupsY, std::string* error);
    // Released once the command buffers that use it completed.
    void ReleaseTexture(Texture* texture);
    // The texture's image as a surface (null before its first upload), to read its levels back.
    const Surface* ImageOf(const Texture* texture) const;
    // The same as a surface to bind, null before the first upload.
    Surface* SurfaceOf(Texture* texture) const;
    // The image a texture was made smaller into at these scales (Downsample.h), while its texels are the ones it was made from; no surface when none
    // is kept. One not asked for in 29 collects is let go, and the least recently asked for past kSmallerKept of a texture.
    DownsampledImage SmallerOf(Texture* texture, double scaleX, double scaleY);
    // Takes the caller's reference.
    void KeepSmaller(Texture* texture, double scaleX, double scaleY, const DownsampledImage& image);
    static constexpr std::size_t kSmallerKept = 4;

    // Device-local bytes written once, kept for the context's life unless released.
    std::optional<BufferRange> CreateConstant(std::span<const std::byte> bytes, std::string* error);
    // A constant range given back, released once the command buffers that use it completed.
    void ReleaseConstant(const BufferRange& constant);

    // One open frame at a time; with `present`, its commands are submitted through the present surface.
    Frame* BeginFrame(std::string* error, Platform::GpuSurface* present = nullptr);
    // What is recorded so far submitted (and waited for, with Wait).
    bool Flush(FrameEnd end, std::string* error);
    bool EndFrame(FrameEnd end, std::string* error);
    // Every command buffer submitted is complete.
    bool Wait(std::string* error);
    // The command buffers submitted up to `ordinal` are complete.
    bool WaitFor(std::uint64_t ordinal, std::string* error);
    // The ordinal of the last command buffer submitted, 0 before the first.
    std::uint64_t Submitted() const;
    // A Read range's bytes, after Wait.
    std::span<const std::byte> Read(const BufferRange& read);
    // A level's rectangle as RGBA floats, flushed and waited for (inside or outside a frame).
    bool ReadBack(const Surface* surface, std::uint32_t level, const Bounds& region, std::vector<float>& rgba,
                  std::string* error);
    // Each pixel stored as the format's texel and read back; texels of a format read as RGBA floats.
    static void AsStored(PixelFormat format, std::span<float> rgba);
    static void FromTexels(PixelFormat format, std::span<const std::uint8_t> texels, std::span<float> rgba);
    // The Read arena's memory property flags (Vulkan's bits); 0 before it is made.
    std::uint32_t ReadMemoryFlags() const;

    const Statistics& Stats() const;
    // What failed in the open frame, empty when nothing did.
    const std::string& Failure() const;
    // Tests: the draws recorded since the frame began (or since ClearDraws).
    const std::vector<DrawRecord>& Draws() const;
    void ClearDraws();

    struct Impl;

private:
    friend class Frame;
    friend class Contents;
    friend class MeshContents;

    Context();
    bool StartCommandBuffer(std::string* error);
    bool MakeTextureImage(Texture* texture, std::string* error);
    bool TakeSurface(Texture* texture, Platform::GpuSurface& from, const std::function<bool(Frame&, const BufferRange&, const BufferRange&)>& convert,
                     std::string* error);
    bool Upload(Texture* texture, const Bounds& region, std::span<const std::byte> texels, std::uint32_t seed, std::string* error);
    void TrimPipelines();
    void DropSmaller(Texture& texture, bool all);
    void TrackSurface(Surface* surface);
    bool MakeImage(Surface* surface, std::string* error);
    void FinalizeSurface(Surface* surface);

    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Render
