#include <Glassier/Render/Region.h>

#include <doctest/doctest.h>

#include <cstdint>
#include <set>
#include <utility>

using namespace Glassier::Render;

namespace {

// The pixels a region covers, for comparing two regions by what they hold rather than by how they cut it.
std::set<std::pair<int, int>> Pixels(const Region& r) {
    std::set<std::pair<int, int>> out;
    for (const Bounds& b : r.Rects())
        for (int y = b.y; y < b.y + b.h; ++y)
            for (int x = b.x; x < b.x + b.w; ++x) out.insert({x, y});
    return out;
}

std::set<std::pair<int, int>> Pixels(const Bounds& b) { return Pixels(Region(b)); }

bool Disjoint(const Region& r) {
    std::size_t total = 0;
    for (const Bounds& b : r.Rects()) total += static_cast<std::size_t>(b.w) * static_cast<std::size_t>(b.h);
    return total == Pixels(r).size();
}

} // namespace

TEST_CASE("Render::Region: the set operations of CA::Shape over integer rectangles") {
    SUBCASE("an empty rectangle makes the empty region") {
        CHECK(Region().Empty());
        CHECK(Region(Bounds {3, 4, 0, 5}).Empty());
        CHECK(Region(Bounds {3, 4, 5, -1}).Empty());
        const Bounds none = Region().GetBounds();
        CHECK(none.w == 0);
        CHECK(none.h == 0);
    }
    SUBCASE("union keeps every pixel once and the bounds of both") {
        Region r(Bounds {0, 0, 10, 10});
        r.Unite(Bounds {5, 5, 10, 10});
        auto want = Pixels(Bounds {0, 0, 10, 10});
        for (auto p : Pixels(Bounds {5, 5, 10, 10})) want.insert(p);
        CHECK(Pixels(r) == want);
        CHECK(Disjoint(r));
        const Bounds b = r.GetBounds();
        CHECK(b.x == 0);
        CHECK(b.y == 0);
        CHECK(b.w == 15);
        CHECK(b.h == 15);
        r.Unite(Bounds {2, 2, 3, 3});   // inside: nothing changes
        CHECK(Pixels(r) == want);
    }
    SUBCASE("intersection and subtraction") {
        Region r(Bounds {0, 0, 10, 10});
        r.Unite(Bounds {20, 0, 10, 10});
        Region i = r;
        i.Intersect(Bounds {5, 2, 20, 4});
        auto want = Pixels(Bounds {5, 2, 5, 4});
        for (auto p : Pixels(Bounds {20, 2, 5, 4})) want.insert(p);
        CHECK(Pixels(i) == want);

        Region s = r;
        s.Subtract(Bounds {2, 2, 4, 4});
        auto left = Pixels(r);
        for (auto p : Pixels(Bounds {2, 2, 4, 4})) left.erase(p);
        CHECK(Pixels(s) == left);
        CHECK(Disjoint(s));

        Region t = r;
        t.Subtract(r);
        CHECK(t.Empty());
    }
    SUBCASE("intersects and contains") {
        Region r(Bounds {0, 0, 10, 10});
        r.Unite(Bounds {20, 0, 10, 10});
        CHECK(r.Intersects(Bounds {9, 9, 5, 5}));
        CHECK_FALSE(r.Intersects(Bounds {10, 0, 10, 10}));
        CHECK_FALSE(r.Intersects(Bounds {9, 9, 0, 5}));
        CHECK(r.Contains(Bounds {1, 1, 8, 8}));
        CHECK_FALSE(r.Contains(Bounds {5, 0, 20, 5}));
    }
}

TEST_CASE("Render::Region: rectangles joined hold the region, stay apart from each other and leave the far ones alone") {
    Region strips;
    for (int i = 0; i < 8; ++i) strips.Unite(Bounds {i * 20, i % 2, 18, 40});
    strips.Unite(Bounds {1000, 0, 10, 10});
    Region joined = strips;
    joined.Join(200);
    CHECK(joined.Count() == 2);
    for (const Bounds& r : strips.Rects()) CHECK(joined.Contains(r));

    // Nothing to waste: only what already makes a rectangle.
    Region halves(Bounds {0, 0, 10, 10});
    halves.Unite(Bounds {10, 0, 10, 10});
    halves.Unite(Bounds {21, 0, 10, 10});
    halves.Join(0);
    CHECK(halves.Count() == 2);

    // The box of the first and the last covers the middle one, which was passed over.
    Region crossed(Bounds {40, 40, 2, 2});
    crossed.Unite(Bounds {0, 0, 100, 10});
    crossed.Unite(Bounds {0, 10, 10, 90});
    crossed.Join(8100);
    REQUIRE(crossed.Count() == 1);
    CHECK(crossed.Rects()[0].w == 100);
    CHECK(crossed.Rects()[0].h == 100);
}
