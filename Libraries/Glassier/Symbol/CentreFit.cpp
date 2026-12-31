#include "Symbol/CentreFit.h"

#include <Glassier/Material/ContinuousCorner.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Glassier::Symbol {

namespace {

//@own: the cross product of the monotone chain
double Cross(Point o, Point a, Point b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

struct Sample {
    Point at;
    Point normal;
};

// The shape's samples (sub_18F305FCC, sub_18F305404): per segment n = ceil(length / step) points at t = i / n, i < n, a line's
// length its chord, a cubic's the sum of its control polygon's chords; the unit normal (-ty, tx) under Solarium, every normal
// negated when the path's signed area is negative, so they point inside.
//@re D CoreUI sub_18F305FCC
std::vector<Sample> ShapeSamples(Rect rect, double radius) {
    const double step = (rect.width + rect.height) / 100.0;
    std::vector<Sample> samples;
    Point at{};
    const auto add = [&](Point p, Point tangent) {
        const double length = std::hypot(tangent.x, tangent.y);
        if (length > 0.0) samples.push_back({p, {-tangent.y / length, tangent.x / length}});
    };
    for (const Material::PathSegment& segment : Material::ContinuousRoundedRect(rect, radius)) {
        if (segment.kind == Material::PathSegment::Kind::Move) {
            at = segment.p[0];
        } else if (segment.kind == Material::PathSegment::Kind::Line) {
            const Point b = segment.p[0];
            const int n = static_cast<int>(std::ceil(std::hypot(b.x - at.x, b.y - at.y) / step));
            for (int i = 0; i < n; ++i) {
                const double t = static_cast<double>(i) / n;
                add({at.x + (b.x - at.x) * t, at.y + (b.y - at.y) * t}, {b.x - at.x, b.y - at.y});
            }
            at = b;
        } else {
            const Point p0 = at, p1 = segment.p[0], p2 = segment.p[1], p3 = segment.p[2];
            const double length = std::hypot(p1.x - p0.x, p1.y - p0.y) + std::hypot(p2.x - p1.x, p2.y - p1.y) +
                                  std::hypot(p3.x - p2.x, p3.y - p2.y);
            const int n = static_cast<int>(std::ceil(length / step));
            for (int i = 0; i < n; ++i) {
                const double t = static_cast<double>(i) / n, s = 1.0 - t;
                const Point p {s * s * s * p0.x + 3 * s * s * t * p1.x + 3 * s * t * t * p2.x + t * t * t * p3.x,
                               s * s * s * p0.y + 3 * s * s * t * p1.y + 3 * s * t * t * p2.y + t * t * t * p3.y};
                const Point d {3 * s * s * (p1.x - p0.x) + 6 * s * t * (p2.x - p1.x) + 3 * t * t * (p3.x - p2.x),
                               3 * s * s * (p1.y - p0.y) + 6 * s * t * (p2.y - p1.y) + 3 * t * t * (p3.y - p2.y)};
                add(p, d);
            }
            at = p3;
        }
    }
    double area = 0.0;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const Point a = samples[i].at, b = samples[(i + 1) % samples.size()].at;
        area += a.x * b.y - b.x * a.y;
    }
    if (area < 0.0) {
        for (Sample& sample : samples) sample.normal = {-sample.normal.x, -sample.normal.y};
    }
    return samples;
}

// The signed distance of `p` to the hull polygon (sub_18F2F7FA0): the nearest edge's distance, negated when an even-odd ray
// crossing count puts `p` inside.
//@re D CoreUI sub_18F2F7FA0
double HullDistance(Point p, std::span<const Point> hull) {
    double nearest = std::numeric_limits<double>::infinity();
    bool inside = false;
    for (std::size_t i = 0; i < hull.size(); ++i) {
        const Point a = hull[i], b = hull[(i + 1) % hull.size()];
        const double dx = b.x - a.x, dy = b.y - a.y, lengthSquared = dx * dx + dy * dy;
        const double t = lengthSquared > 0.0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / lengthSquared, 0.0, 1.0) : 0.0;
        nearest = std::min(nearest, std::hypot(p.x - (a.x + dx * t), p.y - (a.y + dy * t)));
        if ((a.y > p.y) != (b.y > p.y) && p.x <= a.x + (p.y - a.y) / dy * dx) inside = !inside;
    }
    return inside ? -nearest : nearest;
}

// The hull's extent from `centre` toward `toward` (sub_18F2F6AF0): over the hull's edges, the ray's hits within the edge, the
// farthest one's distance.
//@re D CoreUI sub_18F2F6AF0
double HullExtent(Point centre, Point toward, std::span<const Point> hull) {
    const double dx = toward.x - centre.x, dy = toward.y - centre.y, d = std::hypot(dx, dy);
    if (d <= 0.0) return 0.0;
    double extent = 0.0;
    for (std::size_t i = 0; i < hull.size(); ++i) {
        const Point a = hull[i], b = hull[(i + 1) % hull.size()];
        const double ex = b.x - a.x, ey = b.y - a.y, denominator = dx * ey - dy * ex;
        if (denominator == 0.0) continue;
        const double r = ((a.x - centre.x) * ey - (a.y - centre.y) * ex) / denominator;
        const double f = ((a.x - centre.x) * dy - (a.y - centre.y) * dx) / denominator;
        if (r >= 0.0 && f >= 0.0 && f < 1.0 + 0x1p-52) extent = std::max(extent, r * d);
    }
    return extent;
}

} // namespace

//@re D CoreUI sub_18F2F5D14
std::vector<Point> ConvexHull(std::span<const Point> points) {
    std::vector<Point> sorted(points.begin(), points.end());
    std::sort(sorted.begin(), sorted.end(), [](Point a, Point b) { return a.x < b.x || (a.x == b.x && a.y < b.y); });
    if (sorted.size() < 3) return sorted;
    std::vector<Point> hull(2 * sorted.size());
    std::size_t k = 0;
    for (const Point& p : sorted) {
        while (k >= 2 && Cross(hull[k - 2], hull[k - 1], p) <= 0.0) --k;
        hull[k++] = p;
    }
    for (std::size_t i = sorted.size() - 1, lower = k + 1; i > 0; --i) {
        const Point& p = sorted[i - 1];
        while (k >= lower && Cross(hull[k - 2], hull[k - 1], p) <= 0.0) --k;
        hull[k++] = p;
    }
    hull.resize(k - 1);
    return hull;
}

// The weights (sub_18F2F5D14): mean = sum(D) / N; u = clamp(mean - D, 0, mean / 2) / (mean / 2); w = (mean - D)(1 + u^2); the
// offset sum(w n) / N on each axis asked for.
//@re D CoreUI sub_18F2F5D14
Point EncapsulationOffset(std::span<const Point> glyph, Rect rect, double radius, bool adjustX, bool adjustY) {
    const std::vector<Point> hull = ConvexHull(glyph);
    const std::vector<Sample> samples = ShapeSamples(rect, radius);
    if (hull.size() < 3 || samples.empty()) return {};
    std::vector<double> distances;
    distances.reserve(samples.size());
    double sum = 0.0;
    for (const Sample& sample : samples) {
        const double d = HullDistance(sample.at, hull);
        if (!std::isfinite(d)) return {};
        distances.push_back(d);
        sum += d;
    }
    const double n = static_cast<double>(samples.size()), mean = sum / n, half = mean / 2.0;
    Point offset{};
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const double u = half > 0.0 ? std::clamp(mean - distances[i], 0.0, half) / half : 0.0;
        const double w = (mean - distances[i]) * (1.0 + u * u);
        offset.x += w * samples[i].normal.x;
        offset.y += w * samples[i].normal.y;
    }
    return {adjustX ? offset.x / n : 0.0, adjustY ? offset.y / n : 0.0};
}

// The scale step (sub_18F2F5D14, sizeAdjustment 1 or 2): i the sample nearest the hull, m its distance, L = 0.2 P; when m < L the
// margin is the quadratic Bezier's y lane through (L, L), (0.1 P, 0.1 P), (0, 0.1 P) at t = 1 - m / L, which is 0.2 P c +
// 0.1 P (1 - c)^2 for c = clamp(m / L, 0, 1); s = min((d_i - margin) / W_i, 1), d_i the sample's distance to the centre, W_i the
// hull's extent toward it. The offset is multiplied by s.
//@re D CoreUI sub_18F2F5D14
EncapsulationFit FitEncapsulated(std::span<const Point> glyph, Rect rect, double radius, double pointSize) {
    EncapsulationFit fit;
    fit.offset = EncapsulationOffset(glyph, rect, radius, true, true);
    const std::vector<Point> hull = ConvexHull(glyph);
    const std::vector<Sample> samples = ShapeSamples(rect, radius);
    if (hull.size() < 3 || samples.empty()) return fit;
    std::size_t nearest = 0;
    double m = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const double d = HullDistance(samples[i].at, hull);
        if (d < m) m = d, nearest = i;
    }
    const double limit = 0.2 * pointSize;
    if (!(m < limit)) return fit;
    const double c = std::clamp(m / limit, 0.0, 1.0);
    const double margin = 0.2 * pointSize * c + 0.1 * pointSize * (1.0 - c) * (1.0 - c);
    const Point centre {rect.x + rect.width / 2.0, rect.y + rect.height / 2.0};
    const Point at = samples[nearest].at;
    const double extent = HullExtent(centre, at, hull);
    if (extent <= 0.0) return fit;
    fit.scale = std::min((std::hypot(at.x - centre.x, at.y - centre.y) - margin) / extent, 1.0);
    fit.offset = {fit.offset.x * fit.scale, fit.offset.y * fit.scale};
    return fit;
}

} // namespace Glassier::Symbol
