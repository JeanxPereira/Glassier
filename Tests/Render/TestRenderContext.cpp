#include <doctest/doctest.h>

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include "Render/SurfaceRules.h"

#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Render;

namespace {

// A context over a device of its own, or none (and a NOT VERIFIED line) when the machine has no GPU.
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

Surface* Make(Context& context, Bounds bounds, std::uint32_t flags, SurfaceProperties properties = {}) {
    std::string error;
    Surface* surface = context.CreateSurface(bounds, flags, properties, "test", &error);
    REQUIRE_MESSAGE(surface != nullptr, error);
    return surface;
}

} // namespace

TEST_CASE("Render::Context: a surface of no size, or of more than the device takes, is refused with its reason") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    std::string error;
    CHECK(context->CreateSurface({0, 0, 0, 4}, kExactSize, {}, "empty", &error) == nullptr);
    CHECK_FALSE(error.empty());
    error.clear();
    CHECK(context->CreateSurface({0, 0, 1 << 20, 4}, kExactSize, {}, "wide", &error) == nullptr);
    CHECK_FALSE(error.empty());
}

TEST_CASE("Render::Context: a released surface waits 4 collects and is taken again by a request it matches") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    Surface* a = Make(*context, {2, 3, 40, 30}, kExactSize | 0xF);
    context->ReleaseSurface(a);
    CHECK(context->Stats().tracked == 0);
    CHECK(context->Stats().recycled == 1);
    Surface* again = Make(*context, {5, 6, 40, 30}, kExactSize | 0xF);
    CHECK(again == a);
    CHECK((again->marks & kRecycled) != 0);
    CHECK(again->bounds.x == 5);
    CHECK(context->Stats().recycled == 0);
    CHECK(context->Stats().tracked == 1);

    context->ReleaseSurface(again);
    for (int i = 0; i < 3; ++i) context->Collect();
    CHECK(context->Stats().recycled == 1);
    context->Collect();
    CHECK(context->Stats().recycled == 0);

    Surface* longLived = Make(*context, {0, 0, 16, 16}, kExactSize | 0xF);
    longLived->marks |= kLongLived;
    context->ReleaseSurface(longLived);
    for (int i = 0; i < 39; ++i) context->Collect();
    CHECK(context->Stats().recycled == 1);
    context->Collect();
    CHECK(context->Stats().recycled == 0);

    // A retained surface goes to the list at its last release only.
    Surface* held = Make(*context, {0, 0, 16, 16}, kExactSize | 0xF);
    context->RetainSurface(held);
    context->ReleaseSurface(held);
    CHECK(context->Stats().recycled == 0);
    CHECK(context->Stats().tracked == 1);
    context->ReleaseSurface(held);
    CHECK(context->Stats().recycled == 1);
    context->Collect(true);
    CHECK(context->Stats().recycled == 0);
}

TEST_CASE("Render::Context: cache items hold a surface under 192 MiB for 29 collects") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    CacheItem* item = context->CacheFetch({7, 1});
    REQUIRE(item != nullptr);
    CHECK(context->CacheFetch({7, 1}) == item);
    Surface* s = Make(*context, {0, 0, 40, 30}, kExactSize | 0xF);
    context->CacheSetSurface(item, s);
    context->ReleaseSurface(s);   // the item holds its own reference
    CHECK(context->Stats().cacheBytes == 4800);
    CHECK(context->CacheGetSurface(item, {2, 3, 10, 10}) == s);
    CHECK(context->CacheGetSurface(item, {0, 0, 100, 100}) == nullptr);
    CHECK(context->Stats().cacheBytes == 0);

    Surface* t = Make(*context, {0, 0, 40, 30}, kExactSize | 0xF);
    context->CacheSetSurface(item, t);
    context->ReleaseSurface(t);
    CHECK(context->CacheFetch({7, 2}) == item);   // another seed: its surface dropped
    CHECK(context->CacheGetSurface(item, {0, 0, 1, 1}) == nullptr);
    CHECK(context->Stats().cacheBytes == 0);

    Surface* u = Make(*context, {0, 0, 40, 30}, kExactSize | 0xF);
    context->CacheSetSurface(item, u);
    context->ReleaseSurface(u);
    for (int i = 0; i < 29; ++i) context->Collect();
    CHECK(context->CacheGetSurface(item, {0, 0, 1, 1}) == u);
    context->Collect();
    CHECK(context->Stats().cacheBytes == 0);

    // Two 128 MiB surfaces in one collect: the second does not fit under 192 MiB.
    CacheItem* first = context->CacheFetch({1, 1});
    CacheItem* second = context->CacheFetch({2, 1});
    Surface* big1 = Make(*context, {0, 0, 4096, 4096}, kExactSize | 0x10);
    Surface* big2 = Make(*context, {0, 0, 4096, 4096}, kExactSize | 0x10);
    context->CacheSetSurface(first, big1);
    context->CacheSetSurface(second, big2);
    CHECK(context->CacheGetSurface(first, {0, 0, 1, 1}) == big1);
    CHECK(context->CacheGetSurface(second, {0, 0, 1, 1}) == nullptr);
    CHECK(context->Stats().cacheBytes == 128ull << 20);
    // After a collect the first item's surface is of an earlier frame and gives way.
    context->Collect();
    second = context->CacheFetch({2, 1});
    context->CacheSetSurface(second, big2);
    CHECK(context->CacheGetSurface(second, {0, 0, 1, 1}) == big2);
    CHECK(context->CacheGetSurface(first, {0, 0, 1, 1}) == nullptr);
    CHECK(context->Stats().cacheBytes == 128ull << 20);
    context->ReleaseSurface(big1);
    context->ReleaseSurface(big2);
    context->Purge();
    CHECK(context->Stats().cacheBytes == 0);
    CHECK(context->Stats().recycled == 0);
}
