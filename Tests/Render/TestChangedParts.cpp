#include "Render/ChangedParts.h"

#include <doctest/doctest.h>

using namespace Glassier::Render;

namespace {

constexpr std::uint32_t kWidth = 640;   // columns of 20

// The rows' answers for a picture whose changed texels are the rectangles'.
std::vector<RowChanges> RowsOf(std::uint32_t height, std::span<const Bounds> changed) {
    std::vector<RowChanges> rows(height, {kWidth, 0, 0});
    for (const Bounds& b : changed)
        for (int y = b.y; y < b.y + b.h; ++y) {
            RowChanges& r = rows[static_cast<std::size_t>(y)];
            r.first = std::min(r.first, static_cast<std::uint32_t>(b.x)), r.end = std::max(r.end, static_cast<std::uint32_t>(b.x + b.w));
            for (int x = b.x; x < b.x + b.w; ++x) r.columns |= 1u << (static_cast<std::uint32_t>(x) / ChangeColumnWidth(kWidth));
        }
    return rows;
}

bool Holds(std::span<const Bounds> parts, int x, int y) {
    return std::ranges::any_of(parts, [&](const Bounds& b) { return x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h; });
}

} // namespace

TEST_CASE("ChangedParts: nothing for a picture that is the same, and one change as it is") {
    CHECK(ChangedParts(RowsOf(100, {}), kWidth).empty());
    const Bounds one[] = {{33, 10, 50, 7}};
    const std::vector<Bounds> parts = ChangedParts(RowsOf(100, one), kWidth);
    REQUIRE(parts.size() == 1);
    CHECK(parts[0].x == 33);
    CHECK(parts[0].y == 10);
    CHECK(parts[0].w == 50);
    CHECK(parts[0].h == 7);
}

TEST_CASE("ChangedParts: two changes far apart, across or down, are two parts") {
    const Bounds across[] = {{10, 10, 8, 8}, {600, 10, 8, 8}}, down[] = {{10, 10, 8, 8}, {10, 80, 8, 8}};
    CHECK(ChangedParts(RowsOf(100, across), kWidth).size() == 2);
    CHECK(ChangedParts(RowsOf(100, down), kWidth).size() == 2);
}

TEST_CASE("ChangedParts: near rows are one part, and many changes no more than sixteen that hold them all") {
    const Bounds lines[] = {{10, 10, 90, 8}, {10, 24, 60, 8}};
    CHECK(ChangedParts(RowsOf(100, lines), kWidth).size() == 1);
    std::vector<Bounds> many;
    for (int i = 0; i < 40; ++i) many.push_back({(i * 97) % 600, i * 40, 12, 5});
    const std::vector<Bounds> parts = ChangedParts(RowsOf(1600, many), kWidth);
    CHECK(parts.size() <= 16);
    for (const Bounds& b : many) {
        CHECK(Holds(parts, b.x, b.y));
        CHECK(Holds(parts, b.x + b.w - 1, b.y + b.h - 1));
    }
}

TEST_CASE("JoinedParts: pieces of one rectangle come back as it, far ones stay apart, and no more than asked for are left") {
    // A frame around a hole that is a part too, and another part far away.
    const std::vector<Bounds> pieces{{0, 0, 30, 10}, {0, 20, 30, 10}, {0, 10, 10, 10}, {20, 10, 10, 10}, {10, 10, 10, 10}, {500, 500, 10, 10}};
    const std::vector<Bounds> parts = JoinedParts(pieces, 0, 8);
    REQUIRE(parts.size() == 2);
    CHECK(parts[0].w == 30);
    CHECK(parts[0].h == 30);
    CHECK(parts[1].x == 500);
    std::vector<Bounds> many;
    for (int i = 0; i < 20; ++i) many.push_back({i * 50, i * 50, 5, 5});
    const std::vector<Bounds> few = JoinedParts(many, 0, 4);
    CHECK(few.size() == 4);
    for (const Bounds& b : many) CHECK(Holds(few, b.x + 4, b.y + 4));
}
