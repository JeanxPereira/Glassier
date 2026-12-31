#include "Render/MemoryRanges.h"

#include <algorithm>
#include <cstddef>

namespace Glassier::Render {

//@own: one free range, the whole block
MemoryRanges::MemoryRanges(std::uint64_t capacity) : capacity_(capacity) {
    if (capacity > 0) free_.emplace_back(0, capacity);
}

//@own: the first free range that holds the bytes at the alignment, split around them
std::optional<std::uint64_t> MemoryRanges::Allocate(std::uint64_t size, std::uint64_t alignment) {
    const std::uint64_t unit = std::max<std::uint64_t>(alignment, 1);
    if (size == 0) return std::nullopt;
    for (std::size_t i = 0; i < free_.size(); ++i) {
        const auto [offset, length] = free_[i];
        const std::uint64_t at = (offset + unit - 1) / unit * unit;
        const std::uint64_t end = offset + length;
        if (at >= end || size > end - at) continue;
        // What is left before and after the range handed out stays free.
        std::vector<std::pair<std::uint64_t, std::uint64_t>> left;
        if (at > offset) left.emplace_back(offset, at - offset);
        if (at + size < end) left.emplace_back(at + size, end - (at + size));
        free_.erase(free_.begin() + static_cast<std::ptrdiff_t>(i));
        free_.insert(free_.begin() + static_cast<std::ptrdiff_t>(i), left.begin(), left.end());
        return at;
    }
    return std::nullopt;
}

//@own: the range put back among the free ones, merged with the ones it touches
void MemoryRanges::Free(std::uint64_t offset, std::uint64_t size) {
    if (size == 0) return;
    auto it = std::lower_bound(free_.begin(), free_.end(), offset,
                               [](const std::pair<std::uint64_t, std::uint64_t>& r, std::uint64_t at) { return r.first < at; });
    it = free_.insert(it, {offset, size});
    // The one after, then the one before, when they touch it.
    if (auto next = it + 1; next != free_.end() && it->first + it->second == next->first) {
        it->second += next->second;
        free_.erase(next);
    }
    if (it != free_.begin()) {
        auto previous = it - 1;
        if (previous->first + previous->second == it->first) {
            previous->second += it->second;
            free_.erase(it);
        }
    }
}

//@own: whether the one free range is the whole block
bool MemoryRanges::Empty() const {
    return free_.size() == 1 && free_.front().first == 0 && free_.front().second == capacity_;
}

} // namespace Glassier::Render
