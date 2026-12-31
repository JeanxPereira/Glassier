#pragma once

// MetalBufferPool: every byte a draw or a dispatch hands the GPU besides images is carved from buffers of 0x40000 bytes,
// upward and never given back; a filled buffer waits for its command buffer to complete before it is carved again
// (Glassier-Evidence Notes/QuartzCore/RenderContext26B131.md, section Buffer pool). GPU-free: buffers are made and
// released through the two functions the pool is given.

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <optional>

namespace Glassier::Render {

class BufferPool {
public:
    struct Buffer {
        std::uint32_t id = 0;
        std::uint64_t length = 0;
        std::byte* contents = nullptr;
    };
    using Make = std::function<std::optional<Buffer>(std::uint64_t length)>;
    using Release = std::function<void(const Buffer&)>;

    static constexpr std::uint64_t kBufferBytes = 0x40000;
    static constexpr std::size_t kFreeLimit = 32, kTakenLimit = 16, kLargeKept = 2;

    BufferPool(std::uint64_t leastAlignment, Make make, Release release);

    struct Carve {
        Buffer buffer;
        std::uint64_t offset = 0;
    };
    // `size` bytes at `alignment` (a power of two), or none when no buffer could be made.
    std::optional<Carve> AllocBytes(std::uint64_t size, std::uint64_t alignment);
    // A command buffer began: the buffers filled from now on wait for `ordinal`.
    void StartCommandBuffer(std::uint64_t ordinal);
    // The command buffer `ordinal` was submitted: the buffers filled before the next one begins wait for the next one, which
    // reads them.
    void Submitted(std::uint64_t ordinal);
    // A draw was recorded: what is retired from now on may be read by a draw not recorded yet.
    void Mark();
    // The command buffer is submitted before the draw whose bytes were carved since the last Mark: those buffers, and the
    // current one, wait for the next command buffer.
    void DeferSinceMark();
    // The frame ends with no command buffer recorded since `submitted`: the buffers filled since were read by none, and wait
    // only for it.
    void Unread(std::uint64_t submitted);
    // The buffers whose command buffer is at most `completed` are free again; the current one is retired first when asked.
    void Flush(std::uint64_t completed, bool retireCurrent);
    // Whether the command buffer has taken enough buffers to be committed before the next draw.
    bool FlushDue() const;
    // Every free and kept buffer released.
    void ReleaseAll();

    std::size_t FreeCount() const;
    std::size_t LargeCount() const;
    std::size_t RetiredCount() const;
    std::uint32_t Taken() const;

private:
    std::optional<Buffer> AllocateBuffer(std::uint64_t size);
    void Retire(const Buffer& buffer);
    std::optional<Buffer> TakeLarge(std::uint64_t size);
    void KeepLarge(const Buffer& buffer);

    std::uint64_t leastAlignment_;
    Make make_;
    Release release_;
    std::optional<Buffer> current_;                 // +8, +28, +32
    std::uint64_t ordinal_ = 0;                     // +16
    std::uint64_t used_ = 0;                        // +24
    std::uint32_t taken_ = 0;                       // +40
    std::deque<Buffer> free_;                       // +240
    struct Retired {
        Buffer buffer;
        std::uint64_t serial = 0;                   // own: the order of retirement, compared with Mark's
    };
    std::multimap<std::uint64_t, Retired> retired_; // +336
    std::uint64_t serial_ = 0, mark_ = 0;           // own: the retirements counted, and the count at the last Mark
    std::deque<Buffer> large_;                      // own: the staging buffers larger than 0x40000 kept, oldest first
    std::size_t largeTaken_ = 0, largePeak_ = 0;    // own: the large buffers the command buffer took, the most one took
};

} // namespace Glassier::Render
