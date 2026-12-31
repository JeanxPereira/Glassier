#pragma once

#include <Glassier/Render/DrawRecords.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace Glassier::Render {

// What TexelChanges says of a row: its first texel that differs, the one past its last (0 when none does), and a bit for each of the 32
// columns it is cut into that has one.
struct RowChanges {
    std::uint32_t first, end, columns;
};

inline constexpr std::uint32_t kChangeColumns = 32;
constexpr std::uint32_t ChangeColumnWidth(std::uint32_t width) { return (width + kChangeColumns - 1) / kChangeColumns; }

// The changed rows as a few rectangles, from the picture's corner: a cursor at one end and a clock at the other are two small ones and not
// the box of both. A rectangle costs a pass of its own, so near ones stay together, 4 bands of rows and 4 runs in each at most.
//@own: see above
inline std::vector<Bounds> ChangedParts(std::span<const RowChanges> rows, std::uint32_t width) {
    struct Band {
        std::uint32_t top, bottom, first, end, columns;
    };
    std::vector<Band> bands;
    for (std::uint32_t row = 0; row < rows.size(); ++row) {
        const RowChanges& r = rows[row];
        if (r.end == 0) continue;
        if (bands.empty() || bands.back().bottom != row) bands.push_back({row, row + 1, r.first, r.end, r.columns});
        else bands.back() = {bands.back().top, row + 1, std::min(bands.back().first, r.first), std::max(bands.back().end, r.end), bands.back().columns | r.columns};
    }
    for (std::uint32_t gap = 16;; gap *= 2) {
        std::vector<Band> joined;
        for (const Band& b : bands) {
            if (joined.empty() || b.top - joined.back().bottom >= gap) joined.push_back(b);
            else joined.back() = {joined.back().top, b.bottom, std::min(joined.back().first, b.first), std::max(joined.back().end, b.end), joined.back().columns | b.columns};
        }
        bands = std::move(joined);
        if (bands.size() <= 4) break;
    }
    const std::uint32_t column = ChangeColumnWidth(width);
    std::vector<Bounds> parts;
    for (const Band& b : bands) {
        std::vector<std::pair<std::uint32_t, std::uint32_t>> runs;   // columns, the second past the last
        for (std::uint32_t c = 0; c < kChangeColumns; ++c) {
            if ((b.columns >> c & 1u) == 0) continue;
            if (runs.empty() || c - runs.back().second >= 2) runs.emplace_back(c, c + 1);
            else runs.back().second = c + 1;
        }
        if (runs.size() > 4) runs = {{runs.front().first, runs.back().second}};
        for (const auto& [from, to] : runs) {
            const std::uint32_t left = std::max(b.first, from * column), right = std::min(b.end, to * column);
            parts.push_back({static_cast<int>(left), static_cast<int>(b.top), static_cast<int>(right - left), static_cast<int>(b.bottom - b.top)});
        }
    }
    return parts;
}

// Rectangles that each cost a pass, joined while a join adds no more than `waste` pixels of none of them, and past that until `most` are left:
// the pair that adds the least first.
//@own: see above
inline std::vector<Bounds> JoinedParts(std::vector<Bounds> parts, std::int64_t waste, std::size_t most) {
    const auto area = [](const Bounds& b) { return static_cast<std::int64_t>(b.w) * b.h; };
    while (parts.size() > 1) {
        std::size_t first = 0, second = 0;
        std::int64_t least = 0;
        Bounds joined{};
        for (std::size_t i = 0; i < parts.size(); ++i)
            for (std::size_t j = i + 1; j < parts.size(); ++j) {
                const Bounds &a = parts[i], &b = parts[j];
                const int x = std::min(a.x, b.x), y = std::min(a.y, b.y);
                const Bounds box{x, y, std::max(a.x + a.w, b.x + b.w) - x, std::max(a.y + a.h, b.y + b.h) - y};
                if (const std::int64_t added = area(box) - area(a) - area(b); second == 0 || added < least) first = i, second = j, least = added, joined = box;
            }
        if (least > waste && parts.size() <= most) break;
        parts[first] = joined;
        parts.erase(parts.begin() + static_cast<std::ptrdiff_t>(second));
    }
    return parts;
}

} // namespace Glassier::Render
