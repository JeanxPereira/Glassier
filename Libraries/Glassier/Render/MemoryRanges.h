#pragma once

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace Glassier::Render {

// The ranges of one block of device memory the surfaces' images are bound into: the first free range that holds `size`
// bytes at `alignment` is handed out, and a range given back is merged with the free ranges beside it.
class MemoryRanges {
public:
    explicit MemoryRanges(std::uint64_t capacity);
    // The offset of `size` bytes at `alignment` (a power of two), or none when no free range holds them.
    std::optional<std::uint64_t> Allocate(std::uint64_t size, std::uint64_t alignment);
    // The range Allocate handed out at `offset` given back.
    void Free(std::uint64_t offset, std::uint64_t size);
    std::uint64_t Capacity() const { return capacity_; }
    // Whether no range is handed out.
    bool Empty() const;

private:
    std::uint64_t capacity_;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> free_;   // offset and size, by offset, none touching another
};

} // namespace Glassier::Render
