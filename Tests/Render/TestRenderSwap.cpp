#include <doctest/doctest.h>

#include <Glassier/Render/Region.h>
#include "Render/Swap.h"

// CAView's pending damage per buffer (RenderUpdate26B131.md, The driver's damage at a swap): what a frame draws is what
// changed since that buffer was last drawn.

using namespace Glassier::Render;

namespace {

constexpr Bounds kView {0, 0, 100, 80};

bool Covers(const Region& region, const Bounds& rect) { return region.Contains(rect); }

// The rectangles' area, so two regions cut apart differently compare as the same set.
long Area(const Region& region) {
    long sum = 0;
    for (const Bounds& r : region.Rects()) sum += static_cast<long>(r.w) * r.h;
    return sum;
}

} // namespace

TEST_CASE("the swap: the update's damage reaches every buffer") {
    Swap swap(3);
    // Each buffer is drawn once, new, so the pending shapes start empty after a whole draw.
    for (int b = 0; b < 3; ++b) swap.Begin(b, b == 0, Region(), kView);
    const Region damage(Bounds {10, 10, 5, 5});
    const Region first = swap.Begin(0, false, damage, kView);
    CHECK(Area(first) == 25);
    // The buffers that did not draw that frame take it at their next use, after their own frame's damage.
    const Region second = swap.Begin(1, false, Region(), kView);
    CHECK(Area(second) == 25);
    CHECK(Covers(second, {10, 10, 5, 5}));
    const Region third = swap.Begin(2, false, Region(), kView);
    CHECK(Area(third) == 25);
}

TEST_CASE("the swap: a new buffer is damaged whole") {
    Swap swap(2);
    const Region whole = swap.Begin(0, true, Region(), kView);
    CHECK(Covers(whole, kView));
    CHECK(Area(whole) == 100 * 80);
    // Every buffer of the view is drawn whole at its next use (the infinite shape is united into all of them), the new one
    // itself included, which this frame has drawn.
    const Region other = swap.Begin(1, false, Region(), kView);
    CHECK(Area(other) == 100 * 80);
    // The buffer drawn emptied its pending shape.
    const Region again = swap.Begin(0, false, Region(), kView);
    CHECK(again.Empty());
}

TEST_CASE("the swap: a buffer drawn takes its pending shape and leaves the others'") {
    for (const int buffers : {1, 2, 3}) {
        CAPTURE(buffers);
        Swap swap(buffers);
        for (int b = 0; b < buffers; ++b) swap.Begin(b, b == 0, Region(), kView);
        const Bounds a {0, 0, 10, 10}, c {50, 40, 4, 4};
        // Frame 1 on buffer 0 damages a; frame 2 on buffer (1 % buffers) damages c.
        const Region f1 = swap.Begin(0, false, Region(a), kView);
        CHECK(Area(f1) == 100);
        const int second = 1 % buffers;
        const Region f2 = swap.Begin(second, false, Region(c), kView);
        if (buffers == 1) {
            CHECK(Area(f2) == 16);
        } else {
            // Buffer 1 had a pending from frame 1 and now frame 2's own.
            CHECK(Area(f2) == 100 + 16);
            CHECK(Covers(f2, a));
            CHECK(Covers(f2, c));
            // Buffer 0 still holds c only (a it drew itself).
            const Region f3 = swap.Begin(0, false, Region(), kView);
            CHECK(Area(f3) == 16);
            CHECK(Covers(f3, c));
        }
    }
}

TEST_CASE("the swap: the bounds presented are the damage's") {
    Swap swap(2);
    swap.Begin(0, true, Region(kView), kView);
    swap.Begin(1, true, Region(kView), kView);
    Region damage(Bounds {10, 10, 5, 5});
    damage.Unite(Bounds {40, 30, 10, 10});
    // Buffer 0 owes nothing from earlier, buffer 1 owes the damage of the frame before: the bounds presented are this
    // frame's own damage, not what the buffer draws.
    const Region drawn = swap.Begin(1, false, damage, kView);
    const Bounds presented = swap.Presented();
    CHECK(presented.x == 10);
    CHECK(presented.y == 10);
    CHECK(presented.w == 40);
    CHECK(presented.h == 30);
    CHECK(Area(drawn) >= Area(damage));
    // A frame with no damage presents nothing.
    swap.Begin(0, false, Region(), kView);
    CHECK(swap.Presented().w == 0);
    CHECK(swap.Presented().h == 0);
}
