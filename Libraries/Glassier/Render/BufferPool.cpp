#include "Render/BufferPool.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace Glassier::Render {

//@own: the pool's record (new_metal_context allocates it zeroed with the device's least alignment)
BufferPool::BufferPool(std::uint64_t leastAlignment, Make make, Release release)
    : leastAlignment_(std::max<std::uint64_t>(leastAlignment, 1)), make_(std::move(make)), release_(std::move(release)) {}

//@re D QuartzCore __ZN2CA3OGL15MetalBufferPool11alloc_bytesEjjPPU19objcproto9MTLBuffer11objc_objectPj
std::optional<BufferPool::Carve> BufferPool::AllocBytes(std::uint64_t size, std::uint64_t alignment) {
    // a = max(alignment asked, pool+44) (CSEL ... HI at 0x18df51438); start = (pool+24 + a - 1) & -a.
    const std::uint64_t a = std::max(alignment, leastAlignment_);
    std::uint64_t start = (used_ + a - 1) & ~(a - 1);
    // The current buffer serves when pool+28 != start and pool+28 >= start + size (0x18df51454..0x18df51460); with none
    // (pool+24 is 0) the carve takes a buffer.
    const bool fits = current_ && current_->length != start && start + size <= current_->length;
    if (!fits) {
        if (current_) Retire(*current_);
        current_.reset();
        used_ = 0;
        const std::optional<Buffer> next = AllocateBuffer(size);
        if (!next) return std::nullopt;
        current_ = next;
        taken_ += 1;
        start = 0;
    }
    used_ = start + size;
    return Carve {*current_, start};
}

//@re D QuartzCore __ZN2CA3OGL15MetalBufferPool15allocate_bufferEj
std::optional<BufferPool::Buffer> BufferPool::AllocateBuffer(std::uint64_t size) {
    // size <= 0x40000 (CMP W1, #0x40,LSL#12 at 0x18dd4b2dc): the back of the free deque, the buffer freed last. The
    // volatile deque is not kept here (Metal's purgeable state has no counterpart).
    if (size <= kBufferBytes && !free_.empty()) {
        const Buffer buffer = free_.back();
        free_.pop_back();
        return buffer;
    }
    if (size > kBufferBytes) {
        largePeak_ = std::max(largePeak_, ++largeTaken_);
        if (const std::optional<Buffer> kept = TakeLarge(size)) return kept;
    }
    // newBufferWithLength: max(size, 0x40000) options: 0 (0x18dd4b390..0x18dd4b3a8).
    return make_(std::max(size, kBufferBytes));
}

//@re D QuartzCore __ZN2CA3OGL15MetalBufferPool19retire_metal_bufferEPU19objcproto9MTLBuffer11objc_objectm
void BufferPool::Retire(const Buffer& buffer) {
    // (pool+16, buffer) into the multimap +336: it waits for the command buffer open while it was filled.
    retired_.emplace(ordinal_, Retired {buffer, ++serial_});
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext20start_command_bufferEyPKc
void BufferPool::StartCommandBuffer(std::uint64_t ordinal) {
    // The new value of the count Context+5040 into pool+16 (STR X9, [X8,#0x10] at 0x18df59a94); pool+40 zeroed (0x18df59a98).
    ordinal_ = ordinal;
    taken_ = 0;
    largeTaken_ = 0;
}

//@own: Metal fills no buffer between a commit and the next command buffer; here a carve may, for the command buffer that opens next
void BufferPool::Submitted(std::uint64_t ordinal) {
    ordinal_ = ordinal + 1;
}

//@own: the draws carve their bytes before the encoder starts, so a flush there may come between a carve and its draw
void BufferPool::Mark() {
    mark_ = serial_;
}

//@own: the buffers carved for a draw a flush comes before wait for the command buffer that records the draw
void BufferPool::DeferSinceMark() {
    const std::uint64_t next = ordinal_ + 1;
    std::vector<Retired> deferred;
    auto [first, last] = retired_.equal_range(ordinal_);
    for (auto it = first; it != last;) {
        if (it->second.serial > mark_) {
            deferred.push_back(it->second);
            it = retired_.erase(it);
        } else {
            ++it;
        }
    }
    for (const Retired& r : deferred) retired_.emplace(next, r);
    if (current_ && used_ != 0) {
        retired_.emplace(next, Retired {*current_, ++serial_});
        current_.reset();
        used_ = 0;
    }
}

//@own: a frame's carves end with the frame, so a frame that recorded nothing after a submit leaves its buffers to that submit
void BufferPool::Unread(std::uint64_t submitted) {
    std::vector<Retired> unread;
    for (auto it = retired_.upper_bound(submitted); it != retired_.end();) {
        unread.push_back(it->second);
        it = retired_.erase(it);
    }
    for (const Retired& r : unread) retired_.emplace(submitted, r);
    if (current_ && used_ != 0) {
        retired_.emplace(submitted, Retired {*current_, ++serial_});
        current_.reset();
        used_ = 0;
    }
}

//@re D QuartzCore __ZN2CA3OGL15MetalBufferPool10pool_flushEyb
void BufferPool::Flush(std::uint64_t completed, bool retireCurrent) {
    // With retire_current and a current buffer whose pool+24 is not 0: retired, the current fields zeroed (0x18dd4cd98..).
    if (retireCurrent && current_ && used_ != 0) {
        Retire(*current_);
        current_.reset();
        used_ = 0;
    }
    // Every entry whose key is at most `completed` (the upper bound, CMP X21, X10 at 0x18dd4cdec).
    const auto end = retired_.upper_bound(completed);
    for (auto it = retired_.begin(); it != end; ++it) {
        const Buffer& buffer = it->second.buffer;
        if (buffer.length == kBufferBytes) {
            // 32 or more free (CMP X8, #0x20 at 0x18dd4ce28): the front, free longest, goes first. Metal moves it to the
            // volatile deque; it is released here.
            if (free_.size() >= kFreeLimit) {
                release_(free_.front());
                free_.pop_front();
            }
            free_.push_back(buffer);
        } else {
            KeepLarge(buffer);
        }
    }
    retired_.erase(retired_.begin(), end);
}

//@own: a staging buffer larger than 0x40000 kept for the next frame (decision 4)
std::optional<BufferPool::Buffer> BufferPool::TakeLarge(std::uint64_t size) {
    // The kept one with the least waste that holds the size.
    auto best = large_.end();
    for (auto it = large_.begin(); it != large_.end(); ++it)
        if (it->length >= size && (best == large_.end() || it->length < best->length)) best = it;
    if (best == large_.end()) return std::nullopt;
    const Buffer buffer = *best;
    large_.erase(best);
    return buffer;
}

//@own: a staging buffer larger than 0x40000 kept for the next frame (decision 4)
void BufferPool::KeepLarge(const Buffer& buffer) {
    // As many as one command buffer has taken, two at least, the one freed longest ago released first (pool_flush
    // releases every such buffer at once).
    large_.push_back(buffer);
    while (large_.size() > std::max(kLargeKept, largePeak_)) {
        release_(large_.front());
        large_.pop_front();
    }
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext20start_render_encoderEPNS0_12MetalSurfaceEb
bool BufferPool::FlushDue() const {
    // The limit 16 (MOV W10, #0x10; 4 under Context+1585 bit 0, not kept); pool+40 > limit, or pool+40 == limit and
    // pool+24 > pool+28 - (pool+28 >> 4) (SUB W9, W9, W9,LSR#4 at 0x18dd49984).
    if (taken_ > kTakenLimit) return true;
    if (taken_ == kTakenLimit && current_) return used_ > current_->length - (current_->length >> 4);
    return false;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext7collectEb
void BufferPool::ReleaseAll() {
    // collect with `all`: both deques emptied and every buffer in them released (0x18dd4d9d4..0x18dd4db98); the kept
    // large buffers with them.
    for (const Buffer& buffer : free_) release_(buffer);
    free_.clear();
    for (const Buffer& buffer : large_) release_(buffer);
    large_.clear();
}

//@own: how many buffers are free
std::size_t BufferPool::FreeCount() const {
    return free_.size();
}

//@own: how many large buffers are kept
std::size_t BufferPool::LargeCount() const {
    return large_.size();
}

//@own: how many buffers wait for their command buffer
std::size_t BufferPool::RetiredCount() const {
    return retired_.size();
}

//@own: the buffers taken since the command buffer began (pool+40)
std::uint32_t BufferPool::Taken() const {
    return taken_;
}

} // namespace Glassier::Render
