#include <Glassier/Material/ContinuousCorner.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <map>
#include <mutex>
#include <utility>

#include <Glassier/Runtime/Timing.h>
#include <Glassier/Window/Metrics.h>

namespace Glassier::Material {

namespace {

// Each row: to.x, to.y, control1.x, control1.y, control2.x, control2.y, in the unit corner frame.
//@re D AppKit 0x1E2849258 (table read by _NS_CGPathAddContinuousCorner)
constexpr std::array<std::array<double, 6>, 3> CornerTable = {{
    {0.0749114, 0.631494, 0.0, 1.08849, 0.0, 0.868407},
    {0.631494, 0.0749114, 0.16906, 0.372824, 0.372824, 0.16906},
    {1.528665, 0.0, 0.868407, 0.0, 1.08849, 0.0},
}};

// Supersampling grid per pixel side.
//@own: coverage of the mask by an N x N grid (O4); Core Graphics anti-aliasing is unread
constexpr int SupersampleGrid = 8;

// Straight segments per cubic when the path is flattened for coverage.
//@own: flattening step count for the supersampled coverage (O4)
constexpr int FlattenSteps = 32;

// Mask image side for a scale: cap pixels on each side of one centre pixel.
//@own: fractional-scale cap rounding (O20)
constexpr double MaskCapPerPoint = 25.0;

//@re D AppKit _NS_CGPathAddContinuousCorner
void AddCorner(std::vector<PathSegment>& path, int id, Point corner, double radius) {
    const bool swap = id == 2 || id == 4;
    double signX = 1.0, signY = 1.0;
    if (id == 2) signX = -1.0;
    if (id == 8) { signX = -1.0; signY = -1.0; }
    if (id == 4) signY = -1.0;
    const auto transform = [&](double x, double y) {
        if (swap) std::swap(x, y);
        return Point{x * signX * radius + corner.x, y * signY * radius + corner.y};
    };
    const Point start = transform(0.0, Window::ContinuousCornerFactor);
    path.push_back({id == 1 ? PathSegment::Kind::Move : PathSegment::Kind::Line, {start, {}, {}}});
    for (const auto& row : CornerTable) {
        path.push_back({PathSegment::Kind::Cubic,
                        {transform(row[2], row[3]), transform(row[4], row[5]), transform(row[0], row[1])}});
    }
}

//@own: flattening of the path into a polygon for coverage (O4)
std::vector<Point> Flatten(const std::vector<PathSegment>& path) {
    std::vector<Point> polygon;
    Point current{};
    for (const PathSegment& segment : path) {
        if (segment.kind == PathSegment::Kind::Cubic) {
            const Point& a = current;
            const Point& b = segment.p[0];
            const Point& c = segment.p[1];
            const Point& d = segment.p[2];
            for (int i = 1; i <= FlattenSteps; ++i) {
                const double t = static_cast<double>(i) / FlattenSteps;
                const double u = 1.0 - t;
                polygon.push_back({u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * d.x,
                                   u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * d.y});
            }
            current = d;
        } else {
            polygon.push_back(segment.p[0]);
            current = segment.p[0];
        }
    }
    return polygon;
}

// The even-odd test of a point (x, y) against the polygon flips once per edge that spans y and crosses the row to the right of x,
// so a row of sample points shares its crossings: they are found once per row, sorted, and a point is inside when an odd number
// of them lie to its right. Each crossing is the same expression the per-point test evaluates, so the coverage is bit for bit
// the same.
//@own: the x of every polygon edge crossing the row at y, sorted, for the supersampled coverage's even-odd rule (O4)
void RowCrossings(const std::vector<Point>& polygon, double y, std::vector<double>* crossings) {
    crossings->clear();
    const std::size_t count = polygon.size();
    for (std::size_t i = 0, j = count - 1; i < count; j = i++) {
        const Point& a = polygon[i];
        const Point& b = polygon[j];
        if ((a.y > y) != (b.y > y)) crossings->push_back((b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x);
    }
    std::sort(crossings->begin(), crossings->end());
}

//@own: even-odd point-in-polygon for the supersampled coverage (O4): an odd number of the row's crossings lie right of x
bool InsideRow(const std::vector<double>& crossings, double x) {
    const auto right = crossings.end() - std::upper_bound(crossings.begin(), crossings.end(), x);
    return (right & 1) != 0;
}

//@own: mask cap in pixels at a scale (O20)
int CapPixels(double scale) {
    return static_cast<int>(std::lround(MaskCapPerPoint * scale));
}

} // namespace

//@re D AppKit NS_CGPathAddContinuousRoundedRect
std::vector<PathSegment> ContinuousRoundedRect(Rect rect, double radius) { return ContinuousRoundedRect(rect, {radius, radius, radius, radius}); }

//@own: AppKit's path with a radius of its own at each corner
std::vector<PathSegment> ContinuousRoundedRect(Rect rect, const CornerRadii& radii) {
    std::vector<PathSegment> path;
    AddCorner(path, 1, {rect.x, rect.y}, radii.topLeft);
    AddCorner(path, 2, {rect.x + rect.width, rect.y}, radii.topRight);
    AddCorner(path, 8, {rect.x + rect.width, rect.y + rect.height}, radii.bottomRight);
    AddCorner(path, 4, {rect.x, rect.y + rect.height}, radii.bottomLeft);
    path.push_back({PathSegment::Kind::Line, {path.front().p[0], {}, {}}});
    return path;
}

//@re D AppKit -[NSThemeFrame _cornerMask]
Image CornerMaskImage(double scale) {
    const int cap = CapPixels(scale);
    const int side = 2 * cap + 1;
    const std::vector<Point> polygon = Flatten(ContinuousRoundedRect(
        {0.0, 0.0, static_cast<double>(side), static_cast<double>(side)}, Window::CornerRadius * scale));
    Image image = Image::Make(side, side);
    std::vector<std::vector<double>> rows(SupersampleGrid);
    for (int y = 0; y < side; ++y) {
        for (int sy = 0; sy < SupersampleGrid; ++sy) RowCrossings(polygon, y + (sy + 0.5) / SupersampleGrid, &rows[static_cast<std::size_t>(sy)]);
        for (int x = 0; x < side; ++x) {
            int hits = 0;
            for (int sy = 0; sy < SupersampleGrid; ++sy) {
                for (int sx = 0; sx < SupersampleGrid; ++sx) {
                    const double px = x + (sx + 0.5) / SupersampleGrid;
                    if (InsideRow(rows[static_cast<std::size_t>(sy)], px)) ++hits;
                }
            }
            const float coverage = static_cast<float>(hits) / (SupersampleGrid * SupersampleGrid);
            float* pixel = image.Pixel(x, y);
            pixel[0] = coverage;
            pixel[3] = coverage;
        }
    }
    return image;
}

//@own: render_border's stroke over the window's own continuous path; QuartzCore's supercircle texture arithmetic for the stroke is not read
Image CornerBorderImage(double scale, double widthPt) {
    const int cap = CapPixels(scale);
    const int side = 2 * cap + 1;
    const double sidePx = static_cast<double>(side), radiusPx = Window::CornerRadius * scale, widthPx = widthPt * scale;
    const std::vector<Point> outer = Flatten(ContinuousRoundedRect({0.0, 0.0, sidePx, sidePx}, radiusPx));
    const std::vector<Point> inner =
        Flatten(ContinuousRoundedRect({widthPx, widthPx, sidePx - 2.0 * widthPx, sidePx - 2.0 * widthPx}, std::max(radiusPx - widthPx, 0.0)));
    Image image = Image::Make(side, side);
    std::vector<std::vector<double>> outerRows(SupersampleGrid), innerRows(SupersampleGrid);
    for (int y = 0; y < side; ++y) {
        for (int sy = 0; sy < SupersampleGrid; ++sy) {
            const double row = y + (sy + 0.5) / SupersampleGrid;
            RowCrossings(outer, row, &outerRows[static_cast<std::size_t>(sy)]);
            RowCrossings(inner, row, &innerRows[static_cast<std::size_t>(sy)]);
        }
        for (int x = 0; x < side; ++x) {
            int hits = 0;
            for (int sy = 0; sy < SupersampleGrid; ++sy) {
                for (int sx = 0; sx < SupersampleGrid; ++sx) {
                    const double px = x + (sx + 0.5) / SupersampleGrid;
                    if (InsideRow(outerRows[static_cast<std::size_t>(sy)], px) && !InsideRow(innerRows[static_cast<std::size_t>(sy)], px)) ++hits;
                }
            }
            const float coverage = static_cast<float>(hits) / (SupersampleGrid * SupersampleGrid);
            float* pixel = image.Pixel(x, y);
            pixel[0] = coverage;
            pixel[3] = coverage;
        }
    }
    return image;
}

//@own: the side of the corner mask of a scale (CornerMaskImage), without the image
int CornerMaskSide(double scale) {
    return 2 * CapPixels(scale) + 1;
}

namespace {

//@own: the corner mask of a scale, built once per scale and kept for the process; it depends on the scale alone (O20)
const Image& CornerMaskForScale(double scale) {
    static std::mutex mutex;
    static std::map<double, Image> cache; // a node's address survives later insertions
    std::lock_guard<std::mutex> lock(mutex);
    auto it = cache.find(scale);
    if (it == cache.end()) {
        Timing::Scope timing("paint.cornerMaskImage");
        it = cache.emplace(scale, CornerMaskImage(scale)).first;
    }
    return it->second;
}

} // namespace

//@own: the row of the corner mask a row of a body is stretched from (O20)
int BodyMaskSourceRow(int y, int heightPx, double scale) {
    const int cap = CapPixels(scale);
    const int side = CornerMaskSide(scale);
    if (y < cap) return std::min(y, side - 1);
    if (y >= heightPx - cap) return std::max(0, side - (heightPx - y));
    return cap;
}

//@own: one row of the nine-part stretch of the corner mask over a body (O20)
void BodyMaskRow(int widthPx, int heightPx, double scale, int y, float* out) {
    const Image& corner = CornerMaskForScale(scale);
    const int cap = CapPixels(scale);
    const int side = corner.width;
    const int sy = BodyMaskSourceRow(y, heightPx, scale);
    for (int x = 0; x < widthPx; ++x) {
        const int sx = x < cap ? std::min(x, side - 1) : x >= widthPx - cap ? std::max(0, side - (widthPx - x)) : cap;
        out[x] = corner.Pixel(sx, sy)[3];
    }
}

//@own: every row of a body, one after the other (O20)
std::vector<float> BodyMask(int widthPx, int heightPx, double scale) {
    std::vector<float> mask(static_cast<std::size_t>(widthPx) * heightPx);
    for (int y = 0; y < heightPx; ++y) BodyMaskRow(widthPx, heightPx, scale, y, mask.data() + static_cast<std::size_t>(y) * widthPx);
    return mask;
}

} // namespace Glassier::Material
