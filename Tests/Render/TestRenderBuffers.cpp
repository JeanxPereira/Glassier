#include <doctest/doctest.h>

#include "Render/BufferPool.h"
#include "Render/MemoryRanges.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <vector>

using namespace Glassier::Render;

namespace {

// Numbered buffers of the length asked, over host memory; counts what was made and released.
struct FakeDevice {
    std::map<std::uint32_t, std::unique_ptr<std::vector<std::byte>>> live;
    std::vector<std::uint32_t> released;
    std::vector<std::uint64_t> made;
    std::uint32_t next = 1;

    BufferPool Pool(std::uint64_t leastAlignment) {
        return BufferPool(
            leastAlignment,
            [this](std::uint64_t length) -> std::optional<BufferPool::Buffer> {
                auto bytes = std::make_unique<std::vector<std::byte>>(length);
                BufferPool::Buffer buffer {next++, length, bytes->data()};
                live[buffer.id] = std::move(bytes);
                made.push_back(length);
                return buffer;
            },
            [this](const BufferPool::Buffer& buffer) {
                released.push_back(buffer.id);
                live.erase(buffer.id);
            });
    }
};

} // namespace

TEST_CASE("BufferPool: a carve that does not fit retires the buffer and takes the next") {
    FakeDevice device;
    BufferPool pool = device.Pool(256);
    const auto a = pool.AllocBytes(0x3FF00, 4);
    const auto b = pool.AllocBytes(0x200, 4);
    REQUIRE((a && b));
    CHECK(a->buffer.id != b->buffer.id);
    CHECK(b->offset == 0);
    CHECK(device.made.size() == 2);
    CHECK(pool.Taken() == 2);
    CHECK(pool.RetiredCount() == 1);
}

TEST_CASE("BufferPool: a retired buffer is free again once its command buffer completed, never before") {
    FakeDevice device;
    BufferPool pool = device.Pool(256);
    pool.StartCommandBuffer(5);
    REQUIRE(pool.AllocBytes(0x3FF00, 4));
    const auto second = pool.AllocBytes(0x3FF00, 4);
    REQUIRE(second);
    pool.Flush(4, true);
    CHECK(pool.FreeCount() == 0);
    CHECK(pool.RetiredCount() == 2);
    pool.Flush(5, true);
    CHECK(pool.FreeCount() == 2);
    CHECK(pool.RetiredCount() == 0);
    const auto again = pool.AllocBytes(16, 4);
    REQUIRE(again);
    CHECK(again->buffer.id == second->buffer.id);
    CHECK(device.made.size() == 2);
    CHECK(pool.FreeCount() == 1);
}

TEST_CASE("BufferPool: ReleaseAll empties the free and the kept buffers") {
    FakeDevice device;
    BufferPool pool = device.Pool(256);
    pool.StartCommandBuffer(1);
    REQUIRE(pool.AllocBytes(0x3FF00, 4));
    REQUIRE(pool.AllocBytes(0x3FF00, 4));
    REQUIRE(pool.AllocBytes(0x100000, 4));
    pool.Flush(1, true);
    CHECK(pool.FreeCount() == 2);
    CHECK(pool.LargeCount() == 1);
    pool.ReleaseAll();
    CHECK(pool.FreeCount() == 0);
    CHECK(pool.LargeCount() == 0);
    CHECK(device.released.size() == 3);
    CHECK(device.live.empty());
}

TEST_CASE("MemoryRanges: the first free range at the alignment, a range given back merged with its neighbours") {
    MemoryRanges ranges(1024);
    CHECK(ranges.Empty());
    CHECK(ranges.Allocate(100, 64) == std::optional<std::uint64_t> {0});
    CHECK(ranges.Allocate(100, 64) == std::optional<std::uint64_t> {128});   // 100 rounded up to the next 64
    CHECK(ranges.Allocate(10, 256) == std::optional<std::uint64_t> {256});
    CHECK_FALSE(ranges.Empty());
    CHECK_FALSE(ranges.Allocate(800, 1).has_value());
    ranges.Free(128, 100);
    CHECK(ranges.Allocate(28, 1) == std::optional<std::uint64_t> {100});      // the gap before 128, first
    ranges.Free(100, 28);
    ranges.Free(0, 100);
    CHECK(ranges.Allocate(256, 1) == std::optional<std::uint64_t> {0});       // 0..256 merged again
    ranges.Free(0, 256);
    ranges.Free(256, 10);
    CHECK(ranges.Empty());
    CHECK(ranges.Allocate(1024, 1024) == std::optional<std::uint64_t> {0});   // the whole block, merged back
    CHECK_FALSE(ranges.Allocate(1, 1).has_value());
    ranges.Free(0, 1024);
    CHECK(ranges.Empty());
}

TEST_CASE("BufferPool: what is filled after a submit waits for the next command buffer, unless the frame records nothing") {
    FakeDevice device;
    BufferPool pool = device.Pool(256);
    pool.StartCommandBuffer(1);
    REQUIRE(pool.AllocBytes(64, 16));
    pool.Flush(0, true);
    pool.Submitted(1);
    // Two large carves before the next command buffer begins: the first is retired by the second, for command buffer 2.
    REQUIRE(pool.AllocBytes(0x100000, 16));
    REQUIRE(pool.AllocBytes(0x100000, 16));
    pool.Flush(1, false);
    CHECK(pool.LargeCount() == 0);
    CHECK(pool.RetiredCount() == 1);
    // The frame ends with nothing recorded: both wait for command buffer 1 alone.
    pool.Unread(1);
    pool.Flush(1, false);
    CHECK(pool.LargeCount() == 2);
    CHECK(pool.RetiredCount() == 0);
}

TEST_CASE("BufferPool: a flush before a draw defers the buffers carved since the last draw, and the current one") {
    FakeDevice device;
    BufferPool pool = device.Pool(256);
    pool.StartCommandBuffer(1);
    REQUIRE(pool.AllocBytes(0x3FF00, 16));   // a recorded draw's
    pool.Mark();
    REQUIRE(pool.AllocBytes(0x3FF00, 16));   // the next draw's: retires the first buffer, after the mark
    pool.DeferSinceMark();
    pool.Flush(1, true);
    pool.Submitted(1);
    CHECK(pool.FreeCount() == 0);
    CHECK(pool.RetiredCount() == 2);
    pool.StartCommandBuffer(2);
    pool.Flush(2, true);
    CHECK(pool.FreeCount() == 2);
}
