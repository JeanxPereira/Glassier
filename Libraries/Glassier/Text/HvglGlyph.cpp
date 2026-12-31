#include "HvglGlyph.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <cstring>
#include <numbers>
#include <optional>
#include <vector>

namespace Glassier::Text {

namespace {

using Bytes = std::span<const std::uint8_t>;

// The deepest a part holds another (PartTransformRenderer's), and the least turn that has a centre.
constexpr int kDeepest = 50;
constexpr double kLeastTurn = 2.220446049250313e-10;

//@own: a little-endian value at a place, zero past the end: a table cut short draws nothing it does not hold
template <class T>
T Read(Bytes bytes, std::size_t at) {
    static_assert(std::endian::native == std::endian::little);
    T value{};
    if (at <= bytes.size() && bytes.size() - at >= sizeof(T)) std::memcpy(&value, bytes.data() + at, sizeof(T));
    return value;
}

// The rows (a, b, x) and (c, d, y).
struct Matrix {
    double a = 1.0, b = 0.0, x = 0.0, c = 0.0, d = 1.0, y = 0.0;

    //@own: this after `other`
    Matrix operator*(const Matrix& other) const {
        return {a * other.a + b * other.c, a * other.b + b * other.d, a * other.x + b * other.y + x, c * other.a + d * other.c, c * other.b + d * other.d, c * other.x + d * other.y + y};
    }
    //@own: a point through it
    Point Apply(Point p) const { return {a * p.x + b * p.y + x, c * p.x + d * p.y + y}; }
};

//@own: a turn about the origin, counter-clockwise with y up
Matrix Turned(double angle) {
    const double cos = std::cos(angle), sin = std::sin(angle);
    return {cos, -sin, 0.0, sin, cos, 0.0};
}
//@own: a move
Matrix Moved(double x, double y) { return {1.0, 0.0, x, 0.0, 1.0, y}; }

// A column's share: an axis has two, below its default and above it.
//@re D libhvf HVF::BlendContext::setBlendValues
double ShareOf(std::span<const double> axes, std::size_t column) {
    const std::size_t axis = column / 2;
    if (axis >= axes.size()) return 0.0;
    const double value = axes[axis];
    return (value < 0.0) == (column % 2 == 0) ? std::fabs(value) : 0.0;
}

struct Segment {
    Point on, off;
};

//@own: a place on the line from `from` to `to`, by the nearest to `point`, between the two
Point Nearest(Point point, Point from, Point to) {
    const double dx = to.x - from.x, dy = to.y - from.y, largest = std::max(std::fabs(dx), std::fabs(dy));
    if (!(largest > 0.0) || !std::isfinite(largest)) return from;
    const double ux = dx / largest, uy = dy / largest, unit = std::sqrt(ux * ux + uy * uy), length = unit * largest;
    const double nx = ux / unit, ny = uy / unit;
    const double along = std::clamp((point.x - from.x) * nx + (point.y - from.y) * ny, 0.0, length);
    return {from.x + nx * along, from.y + ny * along};
}

// Where a segment's point on the curve ends up between the two off it, by the segment's type.
//@re D libhvf HVF::PartTransformRenderer::adjustShapePoints
void Adjust(std::span<Segment> path, Bytes types) {
    const std::size_t count = path.size();
    for (std::size_t i = 0; i < count; ++i) {
        const Point before = path[i == 0 ? count - 1 : i - 1].off;
        switch (types[i]) {
        case 0: {
            const double t = std::clamp(path[i].on.x, 0.0, 1.0);
            path[i].on = {before.x + (path[i].off.x - before.x) * t, before.y + (path[i].off.y - before.y) * t};
            break;
        }
        case 2: path[i].on = Nearest(path[i].on, before, path[i].off); break;
        case 3: {
            Segment& next = path[i + 1 == count ? 0 : i + 1];
            path[i].on = Nearest(path[i].on, before, next.off), next.on = Nearest(next.on, before, next.off);
            break;
        }
        default: break;
        }
    }
}

struct Drawing {
    Bytes table;
    std::size_t index = 0;
    std::uint32_t parts = 0;
    double scale = 1.0;
    Point fraction;
    GlyphPath path;

    //@own: a part's bytes, none for one the table does not have
    Bytes Part(std::uint32_t part) const {
        if (part >= parts) return {};
        const std::size_t from = index + Read<std::uint32_t>(table, index + 4 * part), to = index + Read<std::uint32_t>(table, index + 4 * (part + 1));
        return from < to && to <= table.size() ? table.subspan(from, to - from) : Bytes{};
    }

    //@own: a point of the font's, in pixels
    Point Place(const Matrix& matrix, Point p) const {
        const Point at = matrix.Apply(p);
        return {at.x * scale + fraction.x, at.y * scale + fraction.y};
    }

    //@re D libhvf HVF::PartTransformRenderer::renderShape
    void Shape(Bytes part, const Matrix& matrix, std::span<const double> axes) {
        const std::size_t own = Read<std::uint16_t>(part, 2), paths = Read<std::uint16_t>(part, 4), segments = Read<std::uint16_t>(part, 6);
        const std::size_t sizes = 8, types = sizes + 2 * paths, master = (types + segments + 7) & ~std::size_t{7}, deltas = master + 32 * segments;
        if (deltas + 64 * own * segments > part.size()) return;
        std::vector<double> points(4 * segments);
        std::memcpy(points.data(), part.data() + master, 32 * segments);
        for (std::size_t column = 0; column < 2 * own; ++column) {
            const double share = ShareOf(axes, column);
            if (share == 0.0) continue;
            for (std::size_t i = 0; i < points.size(); ++i) points[i] += share * Read<double>(part, deltas + 8 * (column * points.size() + i));
        }
        std::vector<Segment> path_;
        for (std::size_t p = 0, first = 0; p < paths; ++p) {
            const std::size_t count = Read<std::uint16_t>(part, sizes + 2 * p);
            if (first + count > segments) return;
            path_.clear();
            for (std::size_t i = first; i < first + count; ++i) path_.push_back({{points[4 * i], points[4 * i + 1]}, {points[4 * i + 2], points[4 * i + 3]}});
            Adjust(path_, part.subspan(types + first, count));
            first += count;
            if (count < 3) continue;
            path.push_back({GlyphSegment::Kind::Move, {Place(matrix, path_[0].on), {}, {}}});
            for (std::size_t i = 0; i < count; ++i) path.push_back({GlyphSegment::Kind::Quad, {Place(matrix, path_[i].off), Place(matrix, path_[i + 1 == count ? 0 : i + 1].on), {}}});
            path.push_back({GlyphSegment::Kind::Close, {}});
        }
    }

    // One row's turn and move at the masters, then each extreme's, a turn and a move at once being a turn about a centre of its own.
    //@re D libhvf HVF::PartTransformRenderer::blendTransforms
    void Places(Bytes part, std::span<Matrix> rows, std::span<const double> axes) const {
        struct Extreme {
            std::size_t row, column;
            double x = 0.0, y = 0.0, turn = 0.0;
        };
        const std::size_t masterMoves = Read<std::uint16_t>(part, 16), masterTurns = Read<std::uint16_t>(part, 18), moves = Read<std::uint16_t>(part, 20), turns = Read<std::uint16_t>(part, 22);
        const std::size_t atMoves = 4 * std::size_t{Read<std::uint16_t>(part, 32)}, atTurns = 4 * std::size_t{Read<std::uint16_t>(part, 34)};
        std::vector<Matrix> made(rows.size());
        const std::size_t turned = atTurns + 4 * masterTurns, turnPlaces = turned + 4 * turns, turnRows = turnPlaces + 4 * turns;
        for (std::size_t i = 0; i < masterTurns; ++i)
            if (const std::size_t row = Read<std::uint16_t>(part, turnRows + 2 * i); row < made.size()) made[row] = Turned(Read<float>(part, atTurns + 4 * i));
        const std::size_t moved = atMoves + 8 * masterMoves, movePlaces = moved + 8 * moves, moveRows = movePlaces + 4 * moves;
        for (std::size_t i = 0; i < masterMoves; ++i)
            if (const std::size_t row = Read<std::uint16_t>(part, moveRows + 2 * i); row < made.size()) made[row] = Moved(Read<float>(part, atMoves + 8 * i), Read<float>(part, atMoves + 8 * i + 4)) * made[row];
        std::vector<Extreme> extremes;
        const auto at = [&](std::size_t row, std::size_t column) -> Extreme& {
            const auto found = std::ranges::find_if(extremes, [&](const Extreme& e) { return e.row == row && e.column == column; });
            return found != extremes.end() ? *found : extremes.emplace_back(row, column);
        };
        for (std::size_t i = 0; i < turns; ++i) at(Read<std::uint16_t>(part, turnPlaces + 4 * i), Read<std::uint16_t>(part, turnPlaces + 4 * i + 2)).turn = Read<float>(part, turned + 4 * i);
        for (std::size_t i = 0; i < moves; ++i) {
            Extreme& one = at(Read<std::uint16_t>(part, movePlaces + 4 * i), Read<std::uint16_t>(part, movePlaces + 4 * i + 2));
            one.x = Read<float>(part, moved + 8 * i), one.y = Read<float>(part, moved + 8 * i + 4);
        }
        std::ranges::stable_sort(extremes, {}, &Extreme::column);
        for (const Extreme& one : extremes) {
            const double share = ShareOf(axes, one.column);
            if (share == 0.0 || one.row >= made.size()) continue;
            const double turn = std::remainder(one.turn, 2.0 * std::numbers::pi);
            if (std::fabs(turn) <= kLeastTurn) {
                made[one.row] = made[one.row] * Moved(share * one.x, share * one.y);
                continue;
            }
            const std::complex<double> centre = std::complex<double>(one.x, one.y) / (1.0 - std::polar(1.0, turn));
            made[one.row] = made[one.row] * (Moved(centre.real(), centre.imag()) * Turned(share * turn) * Moved(-centre.real(), -centre.imag()));
        }
        for (std::size_t i = 0; i < rows.size(); ++i) rows[i] = made[i] * rows[i];
    }

    // `places` and `axes` are the tree's under this part, itself first.
    //@re D libhvf HVF::PartTransformRenderer::renderComposite
    void Composite(Bytes part, const Matrix& matrix, std::span<Matrix> places, std::span<double> axes, int depth) {
        const std::size_t own = Read<std::uint16_t>(part, 2), subparts = Read<std::uint16_t>(part, 4), masterRows = Read<std::uint16_t>(part, 12), extremeRows = Read<std::uint16_t>(part, 14);
        const std::size_t atSubparts = 4 * std::size_t{Read<std::uint16_t>(part, 24)}, columns = 4 * std::size_t{Read<std::uint16_t>(part, 26)}, masters = 4 * std::size_t{Read<std::uint16_t>(part, 28)}, extremes = 4 * std::size_t{Read<std::uint16_t>(part, 30)};
        if (own > axes.size() || places.empty()) return;
        const std::span<const double> mine = axes.first(own);
        const std::span<double> under = axes.subspan(own);
        const std::size_t rowsOfMasters = columns + 2 * (2 * own + 1), rowsOfExtremes = rowsOfMasters + 2 * masterRows;
        const auto add = [&](std::size_t row, double value) {
            if (row < under.size()) under[row] += value;
        };
        for (std::size_t i = 0; i < masterRows; ++i) add(Read<std::uint16_t>(part, rowsOfMasters + 2 * i), Read<float>(part, masters + 4 * i));
        for (std::size_t column = 0; column < 2 * own; ++column) {
            const double share = ShareOf(mine, column);
            if (share == 0.0) continue;
            const std::size_t end = std::min<std::size_t>(Read<std::uint16_t>(part, columns + 2 * (column + 1)), extremeRows);
            for (std::size_t i = Read<std::uint16_t>(part, columns + 2 * column); i < end; ++i) add(Read<std::uint16_t>(part, rowsOfExtremes + 2 * i), share * Read<float>(part, extremes + 4 * i));
        }
        Places(part, places.subspan(1), mine);
        for (std::size_t i = 0; i < subparts; ++i) {
            const std::size_t at = atSubparts + 8 * i, place = 1 + std::size_t{Read<std::uint16_t>(part, at + 4)}, axis = own + Read<std::uint16_t>(part, at + 6);
            const Bytes next = Part(Read<std::uint32_t>(part, at));
            if (next.empty() || place >= places.size() || axis > axes.size()) continue;
            Render(next, matrix * places[place], places.subspan(place), axes.subspan(axis), depth + 1);
        }
    }

    //@re D libhvf HVF::PartTransformRenderer::renderPart
    void Render(Bytes part, const Matrix& matrix, std::span<Matrix> places, std::span<double> axes, int depth) {
        if (depth > kDeepest) return;
        if ((Read<std::uint16_t>(part, 0) & 1) == 0) return Shape(part, matrix, axes);
        const std::size_t parts_ = Read<std::uint16_t>(part, 6), axes_ = Read<std::uint16_t>(part, 8);
        if (parts_ > places.size() || axes_ > axes.size()) return;
        Composite(part, matrix, places.first(parts_), axes.first(axes_), depth);
    }
};

} // namespace

//@re D libhvf HVF::LoaderHVGL::loadPart
GlyphPath HvglGlyphPath(std::span<const std::uint8_t> table, std::uint32_t glyph, std::span<const float> coordinates, double scale, Point fraction) {
    Drawing drawing{.table = table, .index = Read<std::uint32_t>(table, 12), .parts = Read<std::uint32_t>(table, 8), .scale = scale, .fraction = fraction, .path = {}};
    if (Read<std::uint16_t>(table, 0) != 3 || glyph >= Read<std::uint32_t>(table, 16)) return {};
    const Bytes part = drawing.Part(glyph);
    if (part.empty()) return {};
    const bool composite = (Read<std::uint16_t>(part, 0) & 1) != 0;
    const std::size_t own = Read<std::uint16_t>(part, 2);
    std::vector<Matrix> places(composite ? Read<std::uint16_t>(part, 6) : 0);
    std::vector<double> axes(std::max<std::size_t>(composite ? Read<std::uint16_t>(part, 8) : own, own));
    for (std::size_t i = 0; i < std::min(own, coordinates.size()); ++i) axes[i] = coordinates[i];
    drawing.Render(part, {}, places, axes, 0);
    return std::move(drawing.path);
}

} // namespace Glassier::Text
