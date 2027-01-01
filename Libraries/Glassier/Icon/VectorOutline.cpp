// A drawing's paths as the lines the painter fills: curves cut so that no chord is further than a fiftieth of a pixel from its curve, strokes
// as the pieces they are made of.
#include "Icon/VectorArt.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Glassier::Icon {

namespace {

constexpr double kBound = 0.02;   // pixels
constexpr double kPi = std::numbers::pi;

using Lines = std::vector<std::array<float, 4>>;
using Points = std::vector<Point>;

//@own: a subpath's corners, its curves cut for a unit of `scale` pixels
Points Flattened(const ArtSubpath& subpath, double scale) {
    Points out;
    Point at{};
    for (const Material::PathSegment& s : subpath.segments) {
        if (s.kind != Material::PathSegment::Kind::Cubic) {
            out.push_back(at = s.p[0]);
            continue;
        }
        const double ax = at.x - 2 * s.p[0].x + s.p[1].x, ay = at.y - 2 * s.p[0].y + s.p[1].y, bx = s.p[0].x - 2 * s.p[1].x + s.p[2].x, by = s.p[0].y - 2 * s.p[1].y + s.p[2].y;
        const double bend = std::max(std::hypot(ax, ay), std::hypot(bx, by)) * scale;
        const int n = static_cast<int>(std::clamp(std::ceil(std::sqrt(0.75 * bend / kBound)), 1.0, 512.0));
        for (int i = 1; i < n; ++i) {
            const double t = static_cast<double>(i) / n, u = 1 - t, a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t;
            out.push_back({a * at.x + b * s.p[0].x + c * s.p[1].x + d * s.p[2].x, a * at.y + b * s.p[0].y + c * s.p[1].y + d * s.p[2].y});
        }
        out.push_back(at = s.p[2]);
    }
    return out;
}

//@own: how many pixels a unit is, at the most
double ScaleOf(const Affine& to) { return std::max(std::hypot(to.a, to.b), std::hypot(to.c, to.d)); }

//@own: a closed piece's lines; one that is level sweeps nothing
void AddPiece(Lines& out, const Points& corners, const Affine& to) {
    if (corners.size() < 3) return;
    Point from = to(corners.back());
    for (const Point& corner : corners) {
        const Point p = to(corner);
        const std::array<float, 4> line{static_cast<float>(from.x), static_cast<float>(from.y), static_cast<float>(p.x), static_cast<float>(p.y)};
        if (line[1] != line[3]) out.push_back(line);
        from = p;
    }
}

Point Plus(Point p, Point q, double by) { return {p.x + q.x * by, p.y + q.y * by}; }
double Cross(Point p, Point q) { return p.x * q.y - p.y * q.x; }

// A stroke's pieces, each turning the way of (p + n, q + n, q - n, p - n) for a line from p to q and n its right side.
struct Stroker {
    const ArtStroke& stroke;
    const Affine& to;
    double half, scale;
    Lines& out;

    void Arc(Point middle, double from, double sweep) {
        const int n = std::max(2, static_cast<int>(std::ceil(std::abs(sweep) / (2.0 * std::acos(std::clamp(1.0 - kBound / std::max(half * scale, kBound), -1.0, 1.0))))));
        Points fan{middle};
        for (int i = 0; i <= n; ++i) {
            const double angle = from + sweep * i / n;
            fan.push_back({middle.x + half * std::cos(angle), middle.y + half * std::sin(angle)});
        }
        // Against the lines' way, a fan that opens the other way is turned round.
        if (sweep > 0) std::ranges::reverse(fan);
        AddPiece(out, fan, to);
    }
    // Between two lines that meet at a point, on the side that opens.
    void Join(Point at, Point before, Point after) {
        const double turn = Cross(before, after), straight = before.x * after.x + before.y * after.y;
        if (std::abs(turn) < 1e-9 && straight > 0) return;
        const double side = turn > 0 ? 1.0 : -1.0;
        // The outer side's normals: to the left of a turn to the right, in a plane whose y goes down.
        const Point n0{before.y * side, -before.x * side}, n1{after.y * side, -after.x * side};
        if (stroke.join == ArtStroke::Join::Round) {
            const double from = std::atan2(n0.y, n0.x);
            double sweep = std::atan2(n1.y, n1.x) - from;
            while (sweep > kPi) sweep -= 2 * kPi;
            while (sweep < -kPi) sweep += 2 * kPi;
            Arc(at, from, sweep);
            return;
        }
        Points piece{at, Plus(at, n0, half)};
        const double cosine = std::sqrt(std::max(0.0, (1.0 + straight) / 2.0));   // of half the turn: 1 / the miter's length
        if (stroke.join == ArtStroke::Join::Miter && cosine > 1e-6 && 1.0 / cosine <= stroke.miterLimit) {
            const Point middle{n0.x + n1.x, n0.y + n1.y};
            const double length = std::hypot(middle.x, middle.y);
            piece.push_back(Plus(at, middle, half / cosine / length));
        }
        piece.push_back(Plus(at, n1, half));
        if (side > 0) std::ranges::reverse(piece);
        AddPiece(out, piece, to);
    }
    void Cap(Point at, Point away) {
        if (stroke.cap == ArtStroke::Cap::Round) Arc(at, std::atan2(away.y, away.x) - kPi / 2, kPi);
        else if (stroke.cap == ArtStroke::Cap::Square) Bar(at, Plus(at, away, half), away);
    }
    void Bar(Point p, Point q, Point way) {
        const Point right{-way.y, way.x};
        AddPiece(out, {Plus(p, right, half), Plus(q, right, half), Plus(q, right, -half), Plus(p, right, -half)}, to);
    }
    void Run(Points points, bool closed) {
        const auto same = [](Point p, Point q) { return std::hypot(p.x - q.x, p.y - q.y) < 1e-9; };
        points.erase(std::unique(points.begin(), points.end(), same), points.end());
        if (closed && points.size() > 1 && same(points.front(), points.back())) points.pop_back();
        if (points.size() < 2) {
            if (!points.empty() && stroke.cap == ArtStroke::Cap::Round) Arc(points[0], 0, 2 * kPi);
            else if (!points.empty() && stroke.cap == ArtStroke::Cap::Square) Bar({points[0].x - half, points[0].y}, {points[0].x + half, points[0].y}, {1, 0});
            return;
        }
        const std::size_t lines = closed ? points.size() : points.size() - 1;
        Points ways(lines);
        for (std::size_t i = 0; i < lines; ++i) {
            const Point p = points[i], q = points[(i + 1) % points.size()];
            const double length = std::hypot(q.x - p.x, q.y - p.y);
            ways[i] = {(q.x - p.x) / length, (q.y - p.y) / length};
            Bar(p, q, ways[i]);
        }
        for (std::size_t i = 1; i < lines; ++i) Join(points[i], ways[i - 1], ways[i]);
        if (closed) Join(points[0], ways.back(), ways.front());
        else Cap(points.front(), {-ways.front().x, -ways.front().y}), Cap(points.back(), ways.back());
    }
    // The pattern goes on through the whole subpath.
    void Dashed(Points points, bool closed) {
        double total = 0;
        for (const double length : stroke.dash) total += length;
        if (!(total * scale > 0.05) || points.size() < 2) return Run(std::move(points), closed);
        if (closed) points.push_back(points.front());
        const std::size_t count = stroke.dash.size() * (stroke.dash.size() % 2 == 0 ? 1 : 2);
        const auto length = [&](std::size_t i) { return stroke.dash[i % stroke.dash.size()]; };
        double phase = std::fmod(stroke.dashPhase, total * static_cast<double>(count / stroke.dash.size()));
        if (phase < 0) phase += total * static_cast<double>(count / stroke.dash.size());
        std::size_t at = 0;
        while (phase >= length(at)) phase -= length(at), at = (at + 1) % count;
        double left = length(at) - phase;
        Points drawn;
        if (at % 2 == 0) drawn.push_back(points[0]);
        for (std::size_t i = 0; i + 1 < points.size(); ++i) {
            const Point p = points[i], q = points[i + 1];
            const double whole = std::hypot(q.x - p.x, q.y - p.y);
            double gone = 0;
            while (whole - gone > left) {
                gone += left;
                const Point cut{p.x + (q.x - p.x) * gone / whole, p.y + (q.y - p.y) * gone / whole};
                if (at % 2 == 0) drawn.push_back(cut), Run(std::exchange(drawn, {}), false);
                else drawn = {cut};
                at = (at + 1) % count, left = length(at);
            }
            left -= whole - gone;
            if (at % 2 == 0) drawn.push_back(q);
        }
        if (at % 2 == 0) Run(std::move(drawn), false);
    }
};

} // namespace

//@own: the subpaths' lines
Lines FilledOutline(const ArtPath& path, const Affine& to) {
    Lines out;
    for (const ArtSubpath& subpath : path) AddPiece(out, Flattened(subpath, ScaleOf(to)), to);
    return out;
}

//@own: the lines' bars, joins and ends
Lines StrokedOutline(const ArtPath& path, const ArtStroke& stroke, const Affine& to) {
    Lines out;
    if (!(stroke.width > 0)) return out;
    const double scale = ScaleOf(to);
    Stroker stroker{stroke, to, stroke.width / 2, scale, out};
    for (const ArtSubpath& subpath : path) {
        Points points = Flattened(subpath, scale * std::max(1.0, stroke.width * scale / 8));
        if (stroke.dash.empty()) stroker.Run(std::move(points), subpath.closed);
        else stroker.Dashed(std::move(points), subpath.closed);
    }
    return out;
}

} // namespace Glassier::Icon
