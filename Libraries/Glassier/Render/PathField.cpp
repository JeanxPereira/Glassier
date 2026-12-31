// The field image of an SDF element in the contents mode (see PathField.h).
#include <Glassier/Render/PathField.h>

#include <Glassier/Render/Kernel.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace Glassier::Render {

namespace {

// PathField.comp's push constants.
struct Arguments {
    float origin[2];
    float step, zero, one, side;
    std::uint32_t width, height, count, coverage;
    std::uint32_t paint, stops;
    float from[2], to[2];
};

//@own: whether two paths are the same segments
bool SamePath(std::span<const Material::PathSegment> a, std::span<const Material::PathSegment> b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].kind != b[i].kind) return false;
        for (int k = 0; k < 3; ++k)
            if (a[i].p[k].x != b[i].p[k].x || a[i].p[k].y != b[i].p[k].y) return false;
    }
    return true;
}

} // namespace

// SDFLayer.update(shape:): Path.boundingRect (the control points' box, as CGPathGetBoundingBox), CGRectInset(rect, -hi, -hi), CGRectIntegral.
//@re D SwiftUICore SDFLayer.update(shape:size:in:backdropGroupID:)
::Glassier::Rect PathFieldFrame(std::span<const Material::PathSegment> path, double hi) {
    double x0 = 0.0, y0 = 0.0, x1 = 0.0, y1 = 0.0;
    bool any = false;
    for (const Material::PathSegment& s : path)
        for (int k = 0; k < (s.kind == Material::PathSegment::Kind::Cubic ? 3 : 1); ++k) {
            const ::Glassier::Point p = s.p[k];
            if (!any) x0 = x1 = p.x, y0 = y1 = p.y, any = true;
            x0 = std::min(x0, p.x), y0 = std::min(y0, p.y), x1 = std::max(x1, p.x), y1 = std::max(y1, p.y);
        }
    if (!any) return {};
    const double left = std::floor(x0 - hi), top = std::floor(y0 - hi);
    return {left, top, std::ceil(x1 + hi) - left, std::ceil(y1 + hi) - top};
}

//@own: the path's segments for the distance, cubics cut by the bound on a chord's distance from its curve
std::vector<std::array<float, 4>> FlattenPath(std::span<const Material::PathSegment> path, double scale, bool closed) {
    std::vector<std::array<float, 4>> out;
    ::Glassier::Point start{}, at{};
    bool open = false;
    const auto line = [&](::Glassier::Point to) {
        if (to.x != at.x || to.y != at.y) out.push_back({static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(to.x), static_cast<float>(to.y)});
        at = to;
    };
    const auto close = [&] {
        if (open && closed) line(start);
        open = false;
    };
    for (const Material::PathSegment& s : path) {
        if (s.kind == Material::PathSegment::Kind::Move) {
            close();
            start = at = s.p[0], open = true;
        } else if (s.kind == Material::PathSegment::Kind::Line) {
            line(s.p[0]);
        } else {
            const ::Glassier::Point p0 = at, p1 = s.p[0], p2 = s.p[1], p3 = s.p[2];
            // A chord of a cubic cut in n is within |B''| / (8 n^2) of it, and |B''| is at most six times the larger second difference.
            const double ax = p0.x - 2.0 * p1.x + p2.x, ay = p0.y - 2.0 * p1.y + p2.y, bx = p1.x - 2.0 * p2.x + p3.x, by = p1.y - 2.0 * p2.y + p3.y;
            const double bend = std::max(std::hypot(ax, ay), std::hypot(bx, by)) * scale;
            const int n = static_cast<int>(std::clamp(std::ceil(std::sqrt(0.75 * bend / 0.01)), 1.0, 256.0));
            for (int i = 1; i <= n; ++i) {
                const double t = static_cast<double>(i) / n, u = 1.0 - t;
                const double a = u * u * u, b = 3.0 * u * u * t, c = 3.0 * u * t * t, d = t * t * t;
                line(i == n ? p3 : ::Glassier::Point{a * p0.x + b * p1.x + c * p2.x + d * p3.x, a * p0.y + b * p1.y + c * p2.y + d * p3.y});
            }
        }
    }
    close();
    return out;
}

//@own: the crossings of a ray from the point, as PathField.comp counts them
int PathWinding(std::span<const std::array<float, 4>> segments, ::Glassier::Point point) {
    int winding = 0;
    for (const std::array<float, 4>& s : segments) {
        const double cross = (s[2] - s[0]) * (point.y - s[1]) - (s[3] - s[1]) * (point.x - s[0]);
        if (s[1] <= point.y) {
            if (s[3] > point.y && cross > 0.0) ++winding;
        } else if (s[3] <= point.y && cross < 0.0) {
            --winding;
        }
    }
    return winding;
}

namespace {

// The segments by horizontal band: what a height or a range of heights can meet, without the others.
class Bands {
public:
    //@own: every segment in each band its heights reach
    explicit Bands(std::span<const std::array<float, 4>> segments) : bands_(std::clamp<std::size_t>(segments.size() / 4, 1, 1024)) {
        if (segments.empty()) return;
        float low = segments[0][1], high = low;
        for (const std::array<float, 4>& s : segments) low = std::min({low, s[1], s[3]}), high = std::max({high, s[1], s[3]});
        low_ = low;
        if (high > low) perPoint_ = static_cast<double>(bands_.size()) / (static_cast<double>(high) - low_);
        for (const std::array<float, 4>& s : segments)
            for (std::size_t band = At(std::min(s[1], s[3])); band <= At(std::max(s[1], s[3])); ++band) bands_[band].push_back(s);
    }
    //@own: the band of a height, never lower for a greater one
    std::size_t At(double y) const { return static_cast<std::size_t>(std::clamp((y - low_) * perPoint_, 0.0, static_cast<double>(bands_.size() - 1))); }
    //@own: accessor
    const std::vector<std::array<float, 4>>& operator[](std::size_t band) const { return bands_[band]; }

private:
    std::vector<std::vector<std::array<float, 4>>> bands_;
    double low_ = 0.0, perPoint_ = 0.0;
};

} // namespace

//@own: every segment cut at its crossings with the others, a piece kept when the winding is zero on exactly one of its sides
std::vector<std::array<float, 4>> OutlineOf(std::span<const std::array<float, 4>> segments) {
    std::vector<std::array<float, 4>> out;
    std::vector<double> cuts;
    const Bands bands(segments);
    const auto winding = [&](::Glassier::Point point) { return PathWinding(bands[bands.At(point.y)], point); };
    for (std::size_t i = 0; i < segments.size(); ++i) {
        const std::array<float, 4>& a = segments[i];
        const double ax = a[0], ay = a[1], dx = a[2] - ax, dy = a[3] - ay, length = std::hypot(dx, dy);
        if (length == 0.0) continue;
        cuts.assign({0.0, 1.0});
        // The segment itself has no area with itself, and one met in two bands cuts twice at one place: no piece between.
        for (std::size_t band = bands.At(std::min(a[1], a[3])); band <= bands.At(std::max(a[1], a[3])); ++band)
            for (const std::array<float, 4>& b : bands[band]) {
                if (std::max(a[0], a[2]) < std::min(b[0], b[2]) || std::max(b[0], b[2]) < std::min(a[0], a[2]) || std::max(a[1], a[3]) < std::min(b[1], b[3]) ||
                    std::max(b[1], b[3]) < std::min(a[1], a[3]))
                    continue;
                const double ex = static_cast<double>(b[2]) - b[0], ey = static_cast<double>(b[3]) - b[1], area = dx * ey - dy * ex;
                if (area == 0.0) continue;
                const double t = ((b[0] - ax) * ey - (b[1] - ay) * ex) / area, u = ((b[0] - ax) * dy - (b[1] - ay) * dx) / area;
                if (t > 0.0 && t < 1.0 && u >= 0.0 && u <= 1.0) cuts.push_back(t);
            }
        std::sort(cuts.begin(), cuts.end());
        for (std::size_t k = 0; k + 1 < cuts.size(); ++k) {
            const double from = cuts[k], to = cuts[k + 1], middle = 0.5 * (from + to);
            if (to <= from) continue;
            const double nx = dy / length * 1.0e-3, ny = -dx / length * 1.0e-3, x = ax + middle * dx, y = ay + middle * dy;
            if ((winding({x + nx, y + ny}) != 0) == (winding({x - nx, y - ny}) != 0)) continue;
            out.push_back({static_cast<float>(ax + from * dx), static_cast<float>(ay + from * dy), static_cast<float>(ax + to * dx), static_cast<float>(ay + to * dy)});
        }
    }
    return out;
}

//@own: the contents the image is kept in
PathField::PathField(Context& context) : contents_(Contents::Create(context)) {}

//@own: the contents go with their owner
PathField::~PathField() = default;

// SDFLayer.update(shape:)'s contents route: the rectangle, contentsScale the render scale, the texture ceil(scale * w) by ceil(scale * h),
// zero = hi and one = lo; the image at its largest resolution class (RGBA16Float, where G and B hold the gradient as it is).
//@re D SwiftUICore SDFLayer.update(shape:size:in:backdropGroupID:)
std::optional<PathFieldImage> PathField::Set(std::span<const Material::PathSegment> path, float lo, float hi, double scale, std::string* error) {
    return Make(path, lo, hi, scale, 0, 0.0, error);
}

//@own: the path's coverage over one texel's width at its edge, in every channel: what masks a layer to the shape
std::optional<PathFieldImage> PathField::SetCoverage(std::span<const Material::PathSegment> path, double scale, std::string* error,
                                                     const PathPaint& paint) {
    const float half = static_cast<float>(0.5 / scale);
    return Make(path, -half, half, scale, 1, 1.0, error, {}, paint);
}

//@own: the rim of `width` points outside the path as UberShader::sdf_rim covers it, in every channel
std::optional<PathFieldImage> PathField::SetRim(std::span<const Material::PathSegment> path, double width, bool soft, double scale, std::string* error) {
    return Make(path, static_cast<float>(width), soft ? 1.0f : 0.0f, scale, 2, std::ceil(width) + 1.0, error);
}

//@own: a stroke of `width` points inside the path's edge, in every channel
std::optional<PathFieldImage> PathField::SetInnerStroke(std::span<const Material::PathSegment> path, double width, double scale, std::string* error) {
    return Make(path, static_cast<float>(width), 0.0f, scale, 3, 1.0, error);
}

//@own: what of the lines lies between two fractions of their length, the ends cut inside their segments
std::vector<std::array<float, 4>> TrimLines(std::span<const std::array<float, 4>> lines, double start, double end) {
    const auto length = [](const std::array<float, 4>& s) { return std::hypot(static_cast<double>(s[2]) - s[0], static_cast<double>(s[3]) - s[1]); };
    double all = 0.0;
    for (const std::array<float, 4>& s : lines) all += length(s);
    const double from = std::clamp(start, 0.0, 1.0) * all, to = std::clamp(end, 0.0, 1.0) * all;
    std::vector<std::array<float, 4>> out;
    double at = 0.0;
    for (const std::array<float, 4>& s : lines) {
        const double l = length(s), a = std::max(from - at, 0.0), b = std::min(to - at, l);
        at += l;
        if (l <= 0.0 || b <= a) continue;
        const auto on = [&](double t, int axis) { return static_cast<float>(std::lerp(static_cast<double>(s[static_cast<std::size_t>(axis)]), static_cast<double>(s[static_cast<std::size_t>(axis + 2)]), t)); };
        out.push_back({on(a / l, 0), on(a / l, 1), on(b / l, 0), on(b / l, 1)});
    }
    return out;
}

// Where a run closes and both of its ends are drawn, the last dash goes on into the first: it is put before it, and the two are one.
//@own: each run of joined lines gone along, cut where the pattern turns
std::vector<std::array<float, 4>> DashLines(std::span<const std::array<float, 4>> lines, std::span<const double> dash, double phase) {
    constexpr double kDot = 1.0e-3, kMost = 20000.0;
    const auto length = [](const std::array<float, 4>& s) { return std::hypot(static_cast<double>(s[2]) - s[0], static_cast<double>(s[3]) - s[1]); };
    std::vector<double> pattern;
    for (int turn = 0; turn < (dash.size() % 2 == 0 ? 1 : 2); ++turn)
        for (const double each : dash) pattern.push_back(std::max(each, 0.0));
    double period = 0.0, all = 0.0;
    for (const double each : pattern) period += each;
    for (const std::array<float, 4>& s : lines) all += length(s);
    if (!(period > 0.0) || !(all / period * static_cast<double>(pattern.size()) < kMost)) return {lines.begin(), lines.end()};
    double begin = std::fmod(phase, period);
    if (begin < 0.0) begin += period;
    std::vector<std::array<float, 4>> out;
    for (std::size_t from = 0, to = 0; from < lines.size(); from = to) {
        for (to = from + 1; to < lines.size() && lines[to][0] == lines[to - 1][2] && lines[to][1] == lines[to - 1][3];) ++to;
        double run = 0.0;
        for (std::size_t i = from; i < to; ++i) run += length(lines[i]);
        const std::size_t base = out.size();
        std::size_t last = base, line = from;   // where the last dash's lines begin; the line gone along, from `start` on
        bool whole = false, ends = false;       // the first dash begins where the run does; the last one ends where it does
        double start = 0.0, at = -begin;
        for (std::size_t k = 0; at < run; at += pattern[k], k = (k + 1) % pattern.size()) {
            if (k % 2 != 0) continue;
            const double a = std::max(at, 0.0), b = std::min(pattern[k] > 0.0 ? at + pattern[k] : at + kDot, run);
            if (b <= a) continue;
            last = out.size(), ends = b >= run;
            if (last == base) whole = a <= 0.0;
            for (;;) {
                const std::array<float, 4>& s = lines[line];
                const double l = length(s), next = start + l;
                if (l > 0.0 && next > a) {
                    const double t0 = a <= start ? 0.0 : (a - start) / l, t1 = b >= next ? 1.0 : (b - start) / l;
                    const auto on = [&](double t, std::size_t axis) { return static_cast<float>(std::lerp(static_cast<double>(s[axis]), static_cast<double>(s[axis + 2]), t)); };
                    out.push_back({on(t0, 0), on(t0, 1), on(t1, 0), on(t1, 1)});
                }
                if (next >= b || line + 1 == to) break;
                start = next, ++line;
            }
        }
        const bool closes = lines[from][0] == lines[to - 1][2] && lines[from][1] == lines[to - 1][3];
        if (closes && whole && ends && last > base) std::rotate(out.begin() + static_cast<std::ptrdiff_t>(base), out.begin() + static_cast<std::ptrdiff_t>(last), out.end());
    }
    return out;
}

//@own: a run that ends where it began has no end there: it begins inside its first line instead, off any pixel's middle
std::vector<std::array<float, 4>> JoinedLines(std::vector<std::array<float, 4>> lines) {
    std::vector<std::array<float, 4>> out;
    for (std::size_t from = 0, to = 0; from < lines.size(); from = to) {
        for (to = from + 1; to < lines.size() && lines[to][0] == lines[to - 1][2] && lines[to][1] == lines[to - 1][3];) ++to;
        const std::array<float, 4>& first = lines[from];
        if (to - from < 2 || first[0] != lines[to - 1][2] || first[1] != lines[to - 1][3]) {
            out.insert(out.end(), lines.begin() + static_cast<std::ptrdiff_t>(from), lines.begin() + static_cast<std::ptrdiff_t>(to));
            continue;
        }
        const float x = std::lerp(first[0], first[2], 0.4871f), y = std::lerp(first[1], first[3], 0.4871f);
        out.push_back({x, y, first[2], first[3]});
        out.insert(out.end(), lines.begin() + static_cast<std::ptrdiff_t>(from) + 1, lines.begin() + static_cast<std::ptrdiff_t>(to));
        out.push_back({first[0], first[1], x, y});
    }
    return out;
}

// Joins are round whatever the shape's; the image keeps its frame while the stroke is drawn on.
//@own: CAShapeLayer's stroke, about its path from strokeStart to strokeEnd
std::optional<PathFieldImage> PathField::SetStroke(std::span<const Material::PathSegment> path, const PathStroke& stroke, double scale, std::string* error,
                                                   const PathPaint& paint) {
    return Make(path, static_cast<float>(0.5 * stroke.width), 0.0f, scale, stroke.round ? 4 : 5, std::ceil(0.5 * stroke.width) + 1.0, error, stroke, paint);
}

//@own: the image made by the kernel, kept while the path, the range and the scale are the same
std::optional<PathFieldImage> PathField::Make(std::span<const Material::PathSegment> path, float lo, float hi, double scale, unsigned coverage, double grow,
                                              std::string* error, const PathStroke& stroke, const PathPaint& paint) {
    if (image_ && lo == lo_ && hi == hi_ && scale == scale_ && coverage == coverage_ && stroke == stroke_ && paint == paint_ && SamePath(path, path_)) return image_;
    image_.reset();
    const ::Glassier::Rect frame = PathFieldFrame(path, coverage != 0 ? grow : hi);
    const bool stroked = coverage >= 4;
    std::vector<std::array<float, 4>> segments = FlattenPath(path, scale, !stroked);
    if (stroked && (stroke.start > 0.0 || stroke.end < 1.0)) segments = TrimLines(segments, stroke.start, stroke.end);
    if (stroked && !stroke.dash.empty()) segments = DashLines(segments, stroke.dash, stroke.dashPhase);
    if (stroked && !stroke.round) segments = JoinedLines(std::move(segments));
    // A single outline may cross itself, as a star does; the distance ranges are of outlines that do not.
    if (!stroked && (coverage == 1 || std::ranges::count(path, Material::PathSegment::Kind::Move, &Material::PathSegment::kind) > 1)) segments = OutlineOf(segments);
    const int width = static_cast<int>(std::ceil(scale * frame.width)), height = static_cast<int>(std::ceil(scale * frame.height));
    if (segments.empty() || width <= 0 || height <= 0 || (coverage < 2 && !(hi > lo)) || !contents_) {
        if (error != nullptr) *error = "PathField: a path of no area, or an empty distance range";
        return std::nullopt;
    }
    // Which side of a segment is outside: a point just off the first segment's (dy, -dx) side.
    const std::array<float, 4>& first = segments.front();
    const double dx = first[2] - first[0], dy = first[3] - first[1], length = std::hypot(dx, dy);
    const ::Glassier::Point probe{(first[0] + first[2]) * 0.5 + dy / length * 1.0e-3, (first[1] + first[3]) * 0.5 - dx / length * 1.0e-3};
    Arguments arguments{};
    arguments.origin[0] = static_cast<float>(frame.x), arguments.origin[1] = static_cast<float>(frame.y);
    arguments.step = static_cast<float>(1.0 / scale);
    arguments.zero = hi, arguments.one = lo;
    arguments.side = PathWinding(segments, probe) != 0 ? -1.0f : 1.0f;
    arguments.width = static_cast<std::uint32_t>(width), arguments.height = static_cast<std::uint32_t>(height);
    arguments.count = static_cast<std::uint32_t>(segments.size());
    arguments.coverage = coverage;
    // The colours after the segments, each with its place in a second vector.
    arguments.paint = paint.stops.empty() ? 0u : paint.radial ? 2u : 1u, arguments.stops = static_cast<std::uint32_t>(paint.stops.size());
    arguments.from[0] = static_cast<float>(paint.from.x), arguments.from[1] = static_cast<float>(paint.from.y);
    arguments.to[0] = static_cast<float>(paint.radial ? paint.startRadius : paint.to.x), arguments.to[1] = static_cast<float>(paint.radial ? paint.endRadius : paint.to.y);
    for (const PathPaint::Stop& stop : paint.stops) {
        const ::Glassier::Color& c = stop.color;
        segments.push_back({c.r * c.a, c.g * c.a, c.b * c.a, c.a});
        segments.push_back({static_cast<float>(stop.at), 0.0f, 0.0f, 0.0f});
    }
    const std::optional<KernelId> kernel = KernelRegistry::Find("PathField");
    if (!kernel) {
        if (error != nullptr) *error = "PathField: the kernel is not registered";
        return std::nullopt;
    }
    Texture* const texture =
        contents_->Compute(*kernel, std::as_bytes(std::span(segments)), std::as_bytes(std::span(&arguments, 1)), width, height,
                           static_cast<std::uint32_t>((width + 15) / 16), static_cast<std::uint32_t>((height + 15) / 16), error, PixelFormat::Rgba16Float);
    if (texture == nullptr) return std::nullopt;
    path_.assign(path.begin(), path.end()), lo_ = lo, hi_ = hi, scale_ = scale, coverage_ = coverage, stroke_ = stroke, paint_ = paint;
    image_ = PathFieldImage{texture, width, height, frame, scale, hi, lo};
    return image_;
}

} // namespace Glassier::Render
