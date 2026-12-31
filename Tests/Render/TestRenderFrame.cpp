#include <doctest/doctest.h>

#include "../Reference/GlassDrivers.h"
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>
#include <Glassier/Render/Kernel.h>

#include <bit>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Render;

namespace {

std::unique_ptr<Context> MakeContext(std::shared_ptr<Platform::GpuDevice>& gpu) {
    std::string error;
    gpu = Platform::GpuDevice::Create(nullptr, &error);
    if (!gpu) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return nullptr;
    }
    std::unique_ptr<Context> context = Context::Create(gpu, &error);
    REQUIRE_MESSAGE(context != nullptr, error);
    return context;
}

// Surfaces kept across frames, as every stage 1 caller keeps its own (kPersistent).
constexpr std::uint32_t kKept = kExactSize | kPersistent | 0xF;

Surface* Make(Context& context, int w, int h, std::uint32_t flags = kKept) {
    std::string error;
    Surface* surface = context.CreateSurface({0, 0, w, h}, flags, {}, "test", &error);
    REQUIRE_MESSAGE(surface != nullptr, error);
    return surface;
}

Frame* Begin(Context& context) {
    std::string error;
    Frame* frame = context.BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    return frame;
}

void End(Context& context, FrameEnd end = FrameEnd::Wait) {
    std::string error;
    REQUIRE_MESSAGE(context.EndFrame(end, &error), error);
}

// `bytes` of BGRA8 texels staged and copied into the region of the surface, in a frame of its own.
void Fill(Context& context, Surface* surface, const Bounds& region, const std::vector<std::uint8_t>& bytes) {
    Frame* frame = Begin(context);
    const std::optional<BufferRange> range = frame->Allocate(Arena::Staging, bytes.size(), 4);
    REQUIRE(range.has_value());
    std::memcpy(frame->Bytes(*range).data(), bytes.data(), bytes.size());
    REQUIRE(frame->CopyToSurface(*range, surface, region));
    End(context);
}

std::vector<float> Back(Context& context, const Surface* surface, const Bounds& region) {
    std::vector<float> rgba;
    std::string error;
    REQUIRE_MESSAGE(context.ReadBack(surface, 0, region, rgba, &error), error);
    return rgba;
}

std::vector<float> Expected(const std::vector<std::uint8_t>& bytes) {
    std::vector<float> rgba(bytes.size());
    Context::FromTexels(PixelFormat::Bgra8Unorm, bytes, rgba);
    return rgba;
}

std::vector<std::uint8_t> Pattern(std::size_t count, unsigned multiplier, unsigned offset = 0) {
    std::vector<std::uint8_t> bytes(count);
    for (std::size_t k = 0; k < count; ++k) bytes[k] = static_cast<std::uint8_t>((k * multiplier + offset) % 256);
    return bytes;
}

bool AllZero(const std::vector<float>& rgba) {
    for (float v : rgba)
        if (v != 0.0f) return false;
    return true;
}

// Every 8-bit level and its two neighbouring floats, then the specials: NaNs of both signs, infinities, denormals, past 1.
std::vector<float> Levels() {
    std::vector<float> values;
    for (int k = 0; k < 256; ++k) {
        const float v = static_cast<float>(k) / 255.0f;
        values.push_back(v);
        values.push_back(std::nextafter(v, -1.0f));
        values.push_back(std::nextafter(v, 2.0f));
    }
    for (std::uint32_t bits : {0x7FC00000u, 0xFFC00000u, 0x7F800001u, 0x7F800000u, 0xFF800000u, 0x00000001u, 0x80000001u,
                               0x007FFFFFu, 0x3F800001u, 0x477FF000u, 0x477FE000u, 0x38800000u, 0x33000001u})
        values.push_back(std::bit_cast<float>(bits));
    while (values.size() % 4 != 0) values.push_back(0.5f);
    return values;
}

struct StoreArguments {
    std::uint32_t first, count, format;
};

} // namespace

TEST_CASE("Render::Frame: staging bytes reach a surface and come back") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    Surface* s = Make(*context, 40, 30);
    const std::vector<std::uint8_t> bytes = Pattern(4800, 37);
    Fill(*context, s, {0, 0, 40, 30}, bytes);
    CHECK(Back(*context, s, {0, 0, 40, 30}) == Expected(bytes));
    CHECK((s->state & kHasContents) != 0);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Frame: a region copied in keeps the rest") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    Surface* s = Make(*context, 40, 30);
    const std::vector<std::uint8_t> ramp = Pattern(4800, 37);
    Fill(*context, s, {0, 0, 40, 30}, ramp);
    const std::vector<std::uint8_t> region = Pattern(200, 11, 5);
    Fill(*context, s, {3, 4, 10, 5}, region);
    const std::vector<float> back = Back(*context, s, {0, 0, 40, 30});
    const std::vector<float> rampFloats = Expected(ramp), regionFloats = Expected(region);
    for (int y = 0; y < 30; ++y)
        for (int x = 0; x < 40; ++x)
            for (int c = 0; c < 4; ++c) {
                const bool inside = x >= 3 && x < 13 && y >= 4 && y < 9;
                const float want = inside ? regionFloats[((y - 4) * 10 + (x - 3)) * 4 + c] : rampFloats[(y * 40 + x) * 4 + c];
                CHECK(back[(y * 40 + x) * 4 + c] == want);
            }
}

TEST_CASE("Render::Frame: one command buffer takes as many draws as a tree asks, frame after frame") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const KernelId kernel = *KernelRegistry::Find("GlassStoreTexels");
    const std::vector<float> floats = Levels();
    const std::uint32_t pixels = static_cast<std::uint32_t>(floats.size() / 4);
    std::string error;
    const std::optional<BufferRange> constant = context->CreateConstant(std::as_bytes(std::span {floats}), &error);
    REQUIRE_MESSAGE(constant.has_value(), error);
    for (int f = 0; f < 3; ++f) {
        Frame* frame = Begin(*context);
        const std::optional<BufferRange> out = frame->Allocate(Arena::Read, std::uint64_t {pixels} * 4, 256);
        REQUIRE(out.has_value());
        const StoreArguments arguments {0, pixels, 0};
        const BufferRange buffers[2] = {*constant, *out};
        int made = 0;
        while (made < 1600 && frame->Dispatch(kernel, buffers, std::as_bytes(std::span {&arguments, 1}), (pixels + 63) / 64, 1)) ++made;
        CHECK(made == 1600);
        CHECK_MESSAGE(context->EndFrame(FrameEnd::Wait, &error), error);
    }
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Frame: a push with clear and a pop without a draw clears the surface") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    Surface* s = Make(*context, 40, 30);
    Fill(*context, s, {0, 0, 40, 30}, Pattern(4800, 37, 1));
    const std::uint64_t before = context->Stats().passes;
    Frame* frame = Begin(*context);
    frame->PushSurface(s, true, 0);
    CHECK((s->state & kClearPending) != 0);
    frame->PopSurface();
    End(*context);
    CHECK(AllZero(Back(*context, s, {0, 0, 40, 30})));
    CHECK(context->Stats().passes == before + 1);
    CHECK((s->state & kClean) != 0);
    CHECK((s->state & kClearPending) == 0);
    CHECK(s->clearedWidth == 40);
    CHECK(s->clearedHeight == 30);
    frame = Begin(*context);
    frame->PushSurface(s, true, 0);
    CHECK((s->state & kClearPending) == 0);
    frame->PopSurface();
    End(*context);
    CHECK(context->Stats().passes == before + 1);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Frame: a surface given back and taken again in the same frame is cleared when pushed with clear") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    Surface* s = Make(*context, 40, 30);
    Frame* frame = Begin(*context);
    // Attached by its clear, then written by a copy: the frame's attachment holds contents.
    frame->PushSurface(s, true, 0);
    frame->PopSurface();
    const std::vector<std::uint8_t> bytes = Pattern(4800, 37, 4);
    const std::optional<BufferRange> range = frame->Allocate(Arena::Staging, bytes.size(), 4);
    REQUIRE(range.has_value());
    std::memcpy(frame->Bytes(*range).data(), bytes.data(), bytes.size());
    REQUIRE(frame->CopyToSurface(*range, s, {0, 0, 40, 30}));
    // Given back and taken again from the recycle list in the same frame: the same surface, pushed with clear.
    context->ReleaseSurface(s);
    Surface* again = Make(*context, 40, 30);
    REQUIRE(again == s);
    frame->PushSurface(again, true, 0);
    frame->PopSurface();
    CHECK((again->state & kClearPending) == 0);
    End(*context);
    CHECK(AllZero(Back(*context, again, {0, 0, 40, 30})));
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Frame: a flush in the middle of a frame") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    Surface* s = Make(*context, 40, 30);
    Fill(*context, s, {0, 0, 40, 30}, std::vector<std::uint8_t>(4800, 0));
    const std::uint64_t before = context->Stats().submits;
    const std::vector<std::uint8_t> a = Pattern(400, 7, 1), b = Pattern(400, 13, 2);
    Frame* frame = Begin(*context);
    std::optional<BufferRange> range = frame->Allocate(Arena::Staging, a.size(), 4);
    REQUIRE(range.has_value());
    std::memcpy(frame->Bytes(*range).data(), a.data(), a.size());
    REQUIRE(frame->CopyToSurface(*range, s, {0, 0, 10, 10}));
    std::string error;
    REQUIRE_MESSAGE(context->Flush(FrameEnd::Submit, &error), error);
    range = frame->Allocate(Arena::Staging, b.size(), 4);
    REQUIRE(range.has_value());
    std::memcpy(frame->Bytes(*range).data(), b.data(), b.size());
    REQUIRE(frame->CopyToSurface(*range, s, {20, 10, 10, 10}));
    End(*context);
    CHECK(context->Stats().submits == before + 2);
    CHECK(Back(*context, s, {0, 0, 10, 10}) == Expected(a));
    CHECK(Back(*context, s, {20, 10, 10, 10}) == Expected(b));
}

TEST_CASE("Render::Frame: frames with the same carves make no new memory") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const auto round = [&] {
        Frame* frame = Begin(*context);
        REQUIRE(frame->Allocate(Arena::Staging, 0x30000, 4).has_value());
        REQUIRE(frame->Allocate(Arena::Staging, 0x100000, 4).has_value());
        End(*context);
        context->Collect();
    };
    round();
    const std::uint64_t first = context->Stats().memoryAllocations;
    round();
    CHECK(context->Stats().memoryAllocations == first);
    // One frame open at a time.
    Begin(*context);
    std::string error;
    CHECK(context->BeginFrame(&error) == nullptr);
    CHECK_FALSE(error.empty());
    End(*context);
}

TEST_CASE("Render::Frame: a large staging carve of a completed frame is taken again by the next frame") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    // 16 MiB of texels copied into a surface (a compositor tile's floats are as large), above 0x40000.
    constexpr int kSide = 2048;
    constexpr std::uint64_t kLarge = std::uint64_t {kSide} * kSide * 4;
    Surface* s = Make(*context, kSide, kSide);
    std::string error;
    Frame* frame = Begin(*context);
    std::optional<BufferRange> staged = frame->Allocate(Arena::Staging, kLarge, 16);
    REQUIRE(staged.has_value());
    REQUIRE(frame->CopyToSurface(*staged, s, {0, 0, kSide, kSide}));
    End(*context, FrameEnd::Submit);
    // Its command buffer completed after the submit's pool flush: the next frame takes the buffer back, not a new one.
    REQUIRE_MESSAGE(context->WaitFor(context->Submitted(), &error), error);
    const std::uint64_t before = context->Stats().memoryAllocations;
    frame = Begin(*context);
    staged = frame->Allocate(Arena::Staging, kLarge, 16);
    REQUIRE(staged.has_value());
    REQUIRE(frame->CopyToSurface(*staged, s, {0, 0, kSide, kSide}));
    End(*context);
    CHECK(context->Stats().memoryAllocations == before);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Frame: a staging buffer filled after a submit waits for the command buffer that reads it") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    constexpr int kSide = 512;
    constexpr std::uint64_t kLarge = std::uint64_t {kSide} * kSide * 4;
    Surface* s = Make(*context, kSide, kSide);
    Surface* t = Make(*context, kSide, kSide);
    std::string error;
    Frame* frame = Begin(*context);
    std::optional<BufferRange> staged = frame->Allocate(Arena::Staging, kLarge, 16);
    REQUIRE(staged.has_value());
    REQUIRE(frame->CopyToSurface(*staged, s, {0, 0, kSide, kSide}));
    End(*context);
    // Two carves before the frame records anything: the first buffer is retired by the second while no command buffer
    // is open, and the command buffer that then opens reads it. Neither may be free when the command buffer submitted
    // before them completes.
    frame = Begin(*context);
    const std::size_t waiting = context->Stats().stagingWaiting;
    std::optional<BufferRange> first = frame->Allocate(Arena::Staging, kLarge, 16);
    std::optional<BufferRange> second = frame->Allocate(Arena::Staging, kLarge, 16);
    REQUIRE(first.has_value());
    REQUIRE(second.has_value());
    REQUIRE(frame->CopyToSurface(*first, s, {0, 0, kSide, kSide}));
    REQUIRE(frame->CopyToSurface(*second, t, {0, 0, kSide, kSide}));
    End(*context, FrameEnd::Submit);
    CHECK(context->Stats().stagingWaiting == waiting + 2);
    REQUIRE_MESSAGE(context->WaitFor(context->Submitted(), &error), error);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Context: the Read arena is host-cached memory when the device has it") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    CHECK(context->ReadMemoryFlags() == 0u);
    Surface* s = Make(*context, 64, 48);
    const std::vector<std::uint8_t> bytes = Pattern(std::size_t {64} * 48 * 4, 53);
    Fill(*context, s, {0, 0, 64, 48}, bytes);
    CHECK(Back(*context, s, {0, 0, 64, 48}) == Expected(bytes));
    const std::uint32_t flags = context->ReadMemoryFlags();
    CHECK((flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0u);
    const bool cachedType =
        gpu->MemoryType(~0u, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, true) != UINT32_MAX;
    if (cachedType) CHECK((flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) != 0u);
    else std::cout << "NOT VERIFIED: the device has no host-cached memory type\n";
    // A second read of other values: the memory is read anew (invalidated when not coherent).
    const std::vector<std::uint8_t> other = Pattern(bytes.size(), 29, 7);
    Fill(*context, s, {0, 0, 64, 48}, other);
    CHECK(Back(*context, s, {0, 0, 64, 48}) == Expected(other));
    CHECK(Platform::GetValidationCounts().errors == 0);
}
