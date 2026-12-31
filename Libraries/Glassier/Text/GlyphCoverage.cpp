#include "GlyphCoverage.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace Glassier::Text {

namespace {

// Coordinates are fixed point, 12 bits under the pixel.
constexpr int One = 4096, Fraction = One - 1;
constexpr double CoordinateLimit = 1073737729.0;
constexpr double CubicFlatness = 0.0711111111111111;
constexpr int DeepestSplit = 22;
constexpr int SmallestExtent = 31;

struct Fixed {
    int x, y;
};

// An edge from its lower end to its upper, `up` when the outline runs that way.
struct Edge {
    int x0, x1, y0, y1;
    int rise, run;   // dy by the pixel of x and dx by the pixel of y
    bool up;
};

//@re D CoreGraphics aa_lineto
Fixed ToFixed(double x, double y) {
    const auto fix = [](double v) { return static_cast<int>(std::clamp(0.5 + One * v, -CoordinateLimit, CoordinateLimit)); };
    return {fix(x), fix(y)};
}

struct EdgePool {
    std::vector<Edge> edges;
    int minX = std::numeric_limits<int>::max(), minY = minX, maxX = std::numeric_limits<int>::min(), maxY = maxX;
    Fixed at{}, start{};

    //@re D CoreGraphics _aa_edgepool_state_t::add_edges
    void Add(Fixed to) {
        const Fixed from = at;
        at = to;
        const int dx = to.x - from.x, dy = to.y - from.y;
        if (dy == 0) return;
        minX = std::min({minX, from.x, to.x}), maxX = std::max({maxX, from.x, to.x});
        minY = std::min({minY, from.y, to.y}), maxY = std::max({maxY, from.y, to.y});
        const int middle = (from.x + to.x) >> 1;
        int run = static_cast<int>(static_cast<std::int64_t>(dx) * One / dy), rise = 0;
        int x0 = from.x, x1 = to.x;
        if (run == 0) x0 = x1 = middle;
        else if ((rise = static_cast<int>(static_cast<std::int64_t>(dy) * One / dx)) == 0) x0 = x1 = middle;
        if (dy > 0) edges.push_back({x0, x1, from.y, to.y, rise, run, true});
        else edges.push_back({x1, x0, to.y, from.y, rise, run, false});
    }

    // The curve halved until a piece's control points lie within a fifth of a pixel of its chord's.
    //@re D CoreGraphics aa_cubeto
    void Cubic(Point p0, Point p1, Point p2, Point p3, int depth) {
        const auto flat = [](Point a, Point b, Point c) {
            const double x = a.x + c.x - 2.0 * b.x, y = a.y + c.y - 2.0 * b.y;
            return x * x <= CubicFlatness && y * y <= CubicFlatness;
        };
        if (depth > DeepestSplit || (flat(p0, p1, p2) && flat(p1, p2, p3))) return Add(ToFixed(p3.x, p3.y));
        const auto half = [](Point a, Point b) { return Point{(a.x + b.x) * 0.5, (a.y + b.y) * 0.5}; };
        const Point a = half(p0, p1), b = half(p1, p2), c = half(p2, p3), ab = half(a, b), bc = half(b, c), middle = half(ab, bc);
        Cubic(p0, a, ab, middle, depth + 1);
        Cubic(middle, bc, c, p3, depth);
    }
};

// One edge's part of a row, over two columns, its ends in neighbouring ones. `cells` holds each column's change of coverage.
//@re D CoreGraphics aa_merge_2_pixel_edge
void MergeTwoPixels(std::int16_t* cells, int x0, int y0, int x1, int y1) {
    const std::int64_t length = std::max(std::abs(x1 - x0), 1), dy = y1 - y0;
    const int low = std::min(x0, x1), high = std::max(x0, x1);
    const std::int64_t before = One - (low & Fraction), after = high & Fraction, area = before * dy;
    const std::int64_t first = (area * before / length) >> 13, last = (after * dy - area * after / length) >> 13;
    std::int16_t* cell = cells + (low >> 12);
    cell[0] = static_cast<std::int16_t>(cell[0] + first);
    cell[1] = static_cast<std::int16_t>(cell[1] + dy - first - last);
    cell[2] = static_cast<std::int16_t>(cell[2] + last);
}

// The same over three columns or more, `rise` the edge's height by the column.
//@re D CoreGraphics aa_merge_scanline_edge
void MergeScanline(std::int16_t* cells, int x0, int y0, int x1, int y1, int rise) {
    const int low = std::min(x0, x1), high = std::max(x0, x1), step = x1 >= x0 ? rise : -rise;
    const int before = One - (low & Fraction), entry = (before * step) >> 12, corner = (entry * before) >> 13;
    const auto add = [](std::int16_t& cell, int value) { cell = static_cast<std::int16_t>(cell + value); };
    std::int16_t* cell = cells + (low >> 12);
    add(cell[0], corner);
    add(cell[1], entry + (step >> 1) - corner);
    int covered = entry + (step >> 1);
    const int columns = (high >> 12) - (low >> 12);
    for (int i = 2; i < columns; ++i) add(cell[i], step), covered += step;
    const int left = One - (high & Fraction), exit = step - ((((left * step) >> 12) * left) >> 13);
    add(cell[columns], exit);
    add(cell[columns + 1], y1 - (y0 + covered) - exit);
}

// What an edge adds to the row whose bottom is `row`.
//@re D CoreGraphics _aa_edgepool_state_t::cache_render
void MergeEdge(std::int16_t* cells, const Edge& e, int row) {
    int fromX = e.up ? e.x0 : e.x1, toX = e.up ? e.x1 : e.x0;
    int fromY = (e.up ? e.y0 : e.y1) - row, toY = (e.up ? e.y1 : e.y0) - row;
    const auto add = [](std::int16_t& cell, int value) { cell = static_cast<std::int16_t>(cell + value); };
    if (fromX == toX) {
        const int dy = std::clamp(toY, 0, Fraction) - std::clamp(fromY, 0, Fraction);
        const int part = (dy * (One - (toX & Fraction))) >> 12;
        std::int16_t* cell = cells + (toX >> 12);
        add(cell[0], part), add(cell[1], dy - part);
        return;
    }
    const auto across = [&](int dy) { return static_cast<int>((static_cast<std::int64_t>(e.run) * dy) >> 12); };
    if (std::max(fromY, toY) < 1 || std::min(fromY, toY) >= One) return;
    if (fromY < 0) fromX += across(-fromY), fromY = 0;
    else if (fromY > One) fromX += across(One - fromY), fromY = One;
    if (toY < 0) toX += across(-toY), toY = 0;
    else if (toY > One) toX += across(One - toY), toY = One;
    const int columns = (fromX >> 12) - (toX >> 12);
    if (columns == 0) {
        const std::int64_t twice = std::abs(toX - fromX) - 2 * (std::max(fromX, toX) & Fraction) + 2 * One;
        const int part = static_cast<int>((twice * (toY - fromY)) >> 13);
        std::int16_t* cell = cells + (toX >> 12);
        add(cell[0], part), add(cell[1], toY - fromY - part);
    } else if (columns == 1 || columns == -1) {
        MergeTwoPixels(cells, fromX, fromY, toX, toY);
    } else {
        MergeScanline(cells, fromX, fromY, toX, toY, e.rise);
    }
}

} // namespace

//@re D CoreGraphics CGGlyphBitmapCreateWithPathAndDilation_8
GlyphCoverage CoverGlyphPath(const GlyphPath& path) {
    EdgePool pool;
    const auto single = [](Point p) { return Point{static_cast<float>(p.x), static_cast<float>(p.y)}; };
    Point at{};
    for (const GlyphSegment& s : path) {
        const Point a = single(s.points[0]), b = single(s.points[1]), c = single(s.points[2]);
        switch (s.kind) {
        case GlyphSegment::Kind::Move: pool.at = pool.start = ToFixed(a.x, a.y), at = a; break;
        case GlyphSegment::Kind::Line: pool.Add(ToFixed(a.x, a.y)), at = a; break;
        case GlyphSegment::Kind::Quad:
            // The dilator leaves none; an outline drawn without it has them raised here.
            pool.Cubic(at, {(at.x + 2.0 * a.x) / 3.0, (at.y + 2.0 * a.y) / 3.0}, {(b.x + 2.0 * a.x) / 3.0, (b.y + 2.0 * a.y) / 3.0}, b, 0), at = b;
            break;
        case GlyphSegment::Kind::Cubic: pool.Cubic(at, a, b, c, 0), at = c; break;
        case GlyphSegment::Kind::Close: pool.Add(pool.start); break;
        }
    }
    GlyphCoverage result;
    if (pool.edges.empty() || pool.maxX - pool.minX < SmallestExtent || pool.maxY - pool.minY < SmallestExtent) return result;
    const int bottom = pool.minY >> 12;
    result.left = pool.minX >> 12, result.top = (pool.maxY + Fraction) >> 12;
    result.width = ((pool.maxX + Fraction) >> 12) - result.left, result.height = result.top - bottom;
    // An edge writes up to two cells past the last column.
    const std::size_t stride = static_cast<std::size_t>(result.width) + 4;
    std::vector<std::int16_t> cells(stride * static_cast<std::size_t>(result.height));
    for (const Edge& e : pool.edges)
        for (int row = e.y0 >> 12; row * One < e.y1; ++row)
            MergeEdge(cells.data() + static_cast<std::size_t>(row - bottom) * stride - result.left, e, row * One);
    result.bytes.resize(static_cast<std::size_t>(result.width) * static_cast<std::size_t>(result.height));
    for (int y = 0; y < result.height; ++y) {
        const std::int16_t* deltas = cells.data() + static_cast<std::size_t>(result.height - 1 - y) * stride;
        std::uint8_t* out = result.bytes.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(result.width);
        int sum = 0;
        for (int x = 0; x < result.width; ++x) sum += deltas[x], out[x] = static_cast<std::uint8_t>(std::min(std::abs(sum) >> 4, 255));
    }
    return result;
}

} // namespace Glassier::Text
