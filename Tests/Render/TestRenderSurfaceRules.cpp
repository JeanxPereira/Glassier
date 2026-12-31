#include <doctest/doctest.h>

#include "Render/SurfaceRules.h"

#include <cstdint>

using namespace Glassier;
using namespace Glassier::Render;

namespace {

PixelFormat Format(std::uint16_t value) {
    return static_cast<PixelFormat>(value);
}

Surface Listed(std::int32_t width, std::int32_t height, std::uint32_t features, PixelFormat format, std::uint32_t levels) {
    Surface surface;
    surface.width = width, surface.height = height;
    surface.features = features;
    surface.format = format;
    surface.state = kBindable;
    surface.levels = levels;
    return surface;
}

} // namespace

TEST_CASE("RecycleMatches: the match table") {
    const Surface listed = Listed(40, 30, 0x840F, Format(80), 1);
    const SurfaceRequest same {40, 30, 0x840F, Format(80), 1};
    CHECK(RecycleMatches(listed, same, 0));
    CHECK_FALSE(RecycleMatches(listed, {41, 30, 0x840F, Format(80), 1}, 0));
    const Surface loose = Listed(40, 30, 0x040F, Format(80), 1);
    CHECK(RecycleMatches(loose, {39, 30, 0x040F, Format(80), 1}, 0));   // no exact size; 0x400: waste 30 <= 292
    CHECK_FALSE(RecycleMatches(listed, {40, 30, 0x841F, Format(80), 1}, 0));
    CHECK(RecycleMatches(listed, {40, 30, 0x940F, Format(80), 1}, 0));
    CHECK_FALSE(RecycleMatches(listed, {40, 30, 0x840F, Format(115), 1}, 0));

    const Surface pyramid = Listed(40, 30, 0x860F, Format(80), 6);
    CHECK(RecycleMatches(pyramid, {40, 30, 0x860F, Format(80), 4}, 0));
    CHECK_FALSE(RecycleMatches(pyramid, {40, 30, 0x860F, Format(80), 7}, 0));

    const Surface large = Listed(64, 64, 0x040F, Format(80), 1);
    CHECK_FALSE(RecycleMatches(large, {40, 30, 0x040F, Format(80), 1}, 0));   // waste 2896 > 300
    CHECK(RecycleMatches(large, {60, 60, 0x040F, Format(80), 1}, 0));         // waste 496 <= 900

    Surface unbound = Listed(40, 30, 0x4007, Format(80), 1);
    unbound.unbindStamp = 7;
    CHECK_FALSE(RecycleMatches(unbound, {40, 30, 0x4007, Format(80), 1}, 7));
    CHECK(RecycleMatches(unbound, {40, 30, 0x4007, Format(80), 1}, 8));

    Surface counted = listed;
    counted.state = 0;
    CHECK_FALSE(RecycleMatches(counted, same, 0));
}

TEST_CASE("Recycle: a surface that held contents comes back neither clean nor holding contents; a clean one stays clean") {
    const SurfaceRequest wanted {40, 30, 0x840F, Format(80), 1};
    const Bounds bounds {5, 6, 40, 30};

    Surface held = Listed(40, 30, 0x840F, Format(80), 1);
    held.state = kBindable | kHasContents | (1u << 28);
    held.marks = kOpaque | kNeverRecycled;
    held.highestLevelFilled = 3;
    Recycle(held, bounds, wanted);
    CHECK((held.state & kHasContents) == 0);
    CHECK((held.state & kClean) == 0);
    CHECK((held.state & kBindable) != 0);
    CHECK(held.marks == (0x1u | kRecycled));
    CHECK(held.highestLevelFilled == 0);
    CHECK(held.bounds.x == 5);
    CHECK(held.bounds.w == 40);
    CHECK(held.usedWidth == 40);   // min(40 + 1, 40)
    CHECK(held.usedHeight == 30);

    Surface clean = Listed(40, 30, 0x840F, Format(80), 1);
    clean.state = kBindable | kHasContents | kClean | (1u << 28);
    clean.clearedWidth = 40, clean.clearedHeight = 30;
    Recycle(clean, bounds, wanted);
    CHECK((clean.state & kClean) != 0);

    Surface wider = Listed(48, 30, 0x040F, Format(80), 1);
    wider.state = kBindable | kHasContents | kClean | (1u << 28);
    wider.clearedWidth = 40, wider.clearedHeight = 30;
    Recycle(wider, {0, 0, 44, 30}, {44, 30, 0x040F, Format(80), 1});
    CHECK(wider.usedWidth == 45);
    CHECK((wider.state & kClean) == 0);
}
