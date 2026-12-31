#include <Glassier/Symbol/Glyph.h>
#include <Glassier/Symbol/StrokeClip.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>

namespace Glassier::Symbol {

namespace {

// The progress within which two values are one, and the round cap's handle.
//@re D RenderBox RB::Path::ClipStroke::Transform::emit
constexpr double kNear = 1e-4;
//@re D RenderBox RB::Path::ClipStroke::Clipper::emit_cap
constexpr double kKappa = 0.5522847498;

//@own: vector arithmetic on points
Point Along(const Point& p, const Point& direction, double by) { return {p.x + direction.x * by, p.y + direction.y * by}; }
//@own: vector arithmetic on points
double Distance(const Point& a, const Point& b) { return std::hypot(b.x - a.x, b.y - a.y); }
//@own: vector arithmetic on points
Point Direction(const Point& a, const Point& b) {
    const double d = Distance(a, b);
    return d > 0.0 ? Point{(b.x - a.x) / d, (b.y - a.y) / d} : Point{};
}
//@own: a point on a cubic
Point CubicAt(const Point& a, const Point& b, const Point& c, const Point& d, double t) {
    const double u = 1.0 - t, i = u * u * u, j = 3.0 * u * u * t, k = 3.0 * u * t * t, l = t * t * t;
    return {i * a.x + j * b.x + k * c.x + l * d.x, i * a.y + j * b.y + k * c.y + l * d.y};
}

// Every element of a path with the point it starts from; the points it consumes, a quad's as a cubic's.
//@own: the walk the measures and the outlines share
template <typename Visit>
void Walk(const GlyphPath& path, const Visit& visit) {
    Point at{}, start{};
    std::size_t next = 0;
    for (const ElementKind kind : path.kinds) {
        const Point* const p = path.points.data() + next;
        const Point from = at;
        switch (kind) {
            case ElementKind::Move: at = start = p[0], next += 1, visit(kind, from, at, at, at); break;
            case ElementKind::Line: at = p[0], next += 1, visit(kind, from, from, at, at); break;
            case ElementKind::Quad: {
                at = p[1], next += 2;
                visit(kind, from, Point{from.x + (p[0].x - from.x) * 2.0 / 3.0, from.y + (p[0].y - from.y) * 2.0 / 3.0},
                      Point{at.x + (p[0].x - at.x) * 2.0 / 3.0, at.y + (p[0].y - at.y) * 2.0 / 3.0}, at);
                break;
            }
            case ElementKind::Cubic: at = p[2], next += 3, visit(kind, from, p[0], p[1], at); break;
            case ElementKind::Close: at = start, visit(kind, from, from, at, at); break;
        }
    }
}

// The curves' chords: fine enough that a cut is a small part of a pixel off at any size a symbol is drawn.
constexpr int kChords = 48;

// A closed outline as a polyline, the edge back to its first point implied, with the distance of each point from the first along it.
struct Outline {
    std::vector<Point> points;
    std::vector<double> along;
    double length = 0.0;

    //@own: a point, unless it is the last again
    void Add(const Point& p) {
        if (points.empty() || Distance(points.back(), p) > 1e-9) points.push_back(p);
    }
    //@own: the lengths once all points are there
    void Finish() {
        while (points.size() > 1 && Distance(points.back(), points.front()) <= 1e-9) points.pop_back();
        along.assign(points.size(), 0.0);
        for (std::size_t i = 1; i < points.size(); ++i) along[i] = along[i - 1] + Distance(points[i - 1], points[i]);
        length = points.empty() ? 0.0 : along.back() + Distance(points.back(), points.front());
    }
    //@own: a distance within one turn
    double Wrap(double s) const {
        s = std::fmod(s, length);
        return s < 0.0 ? s + length : s;
    }
    //@own: the edge a distance within a turn lies on
    std::size_t Edge(double s) const {
        const auto next = std::upper_bound(along.begin(), along.end(), s);
        return next == along.begin() ? 0 : static_cast<std::size_t>(next - along.begin()) - 1;
    }
    //@own: the point at a distance
    Point At(double s) const {
        s = Wrap(s);
        const std::size_t i = Edge(s);
        return Along(points[i], Direction(points[i], points[(i + 1) % points.size()]), s - along[i]);
    }
    //@own: the way the outline goes just before or after a distance
    Point Heading(double s, bool before) const {
        const std::size_t i = Edge(Wrap(s + (before ? -1e-7 : 1e-7) * length));
        return Direction(points[i], points[(i + 1) % points.size()]);
    }
    //@own: the outline from a distance on, both ends included
    std::vector<Point> Part(double from, double by) const {
        std::vector<Point> part{At(from)};
        const double begin = Wrap(from), end = begin + by;
        std::size_t i = Edge(begin) + 1;
        for (std::size_t n = 0; n < 2 * points.size(); ++n, ++i) {
            if (along[i % points.size()] + static_cast<double>(i / points.size()) * length >= end - 1e-12 * length) break;
            part.push_back(points[i % points.size()]);
        }
        part.push_back(At(from + by));
        return part;
    }
};

// A keyframe on one outline, its places as distances.
struct Mark {
    double s0, s1, progress;
    bool bisection;
};

struct Stroke {
    Outline outline;
    std::vector<Mark> marks;
};

//@own: each subpath as an outline
std::vector<Outline> OutlinesOf(const GlyphPath& path) {
    std::vector<Outline> outlines;
    bool open = false;
    Walk(path, [&](ElementKind kind, const Point& a, const Point& b, const Point& c, const Point& d) {
        if (kind == ElementKind::Move || !open) outlines.emplace_back().Add(kind == ElementKind::Move ? d : a);
        open = kind != ElementKind::Close;
        if (kind == ElementKind::Quad || kind == ElementKind::Cubic)
            for (int i = 1; i <= kChords; ++i) outlines.back().Add(CubicAt(a, b, c, d, static_cast<double>(i) / kChords));
        else outlines.back().Add(d);
    });
    for (Outline& outline : outlines) outline.Finish();
    return outlines;
}

//@re D RenderBox RB::Path::ClipStroke::Transform::subpath_keyframes
std::vector<Stroke> StrokesOf(const GlyphPath& path, std::span<const StrokeKeyframe> keyframes) {
    std::vector<Stroke> strokes;
    for (Outline& outline : OutlinesOf(path)) strokes.push_back({std::move(outline), {}});
    for (const StrokeKeyframe& k : keyframes) {
        Stroke& stroke = strokes[static_cast<std::size_t>(k.d0)];
        const double length = stroke.outline.length;
        stroke.marks.push_back({(k.d0 - std::floor(k.d0)) * length, (k.d1 - std::floor(k.d1)) * length, k.progress, (k.flags & StrokeKeyframe::Bisection) != 0});
    }
    return strokes;
}

// The progress along an outline: linear in its length from one keyframe's place to the next, around it.
struct Progress {
    struct Place {
        double s, progress;
    };
    std::vector<Place> places;
    double least = 0.0, most = 0.0, length = 0.0, speed = 0.0;

    //@re D RenderBox RB::Path::ClipStroke::Transform::make_keyframes
    explicit Progress(const Stroke& stroke) : length(stroke.outline.length) {
        for (const Mark& mark : stroke.marks) places.push_back({mark.s0, mark.progress}), places.push_back({mark.s1, mark.progress});
        std::ranges::stable_sort(places, {}, &Place::s);
        const auto [low, high] = std::ranges::minmax(places, {}, &Place::progress);
        least = low.progress, most = high.progress;
        double way = 0.0, gone = 0.0;
        for (std::size_t i = 0; i < places.size(); ++i) {
            const auto [a, b] = Between(i + 1);
            if (std::abs(b.progress - a.progress) >= kNear) way += b.s - a.s, gone += std::abs(b.progress - a.progress);
        }
        speed = gone > 0.0 ? way / gone : 0.0;
    }
    //@own: the places before and after the gap `next` counts, around the outline
    std::pair<Place, Place> Between(std::size_t next) const {
        const Place first = places.front(), last = places.back();
        if (next == 0) return {{last.s - length, last.progress}, first};
        if (next == places.size()) return {last, {first.s + length, first.progress}};
        return {places[next - 1], places[next]};
    }
    //@own: the places a distance lies between
    std::pair<Place, Place> Around(double s) const {
        return Between(static_cast<std::size_t>(std::ranges::upper_bound(places, s, {}, &Place::s) - places.begin()));
    }
    //@own: the progress between two places
    static double Mix(const std::pair<Place, Place>& gap, double s) {
        const double span = gap.second.s - gap.first.s;
        return span > 0.0 ? gap.first.progress + (s - gap.first.s) / span * (gap.second.progress - gap.first.progress) : gap.second.progress;
    }
    //@own: how long the gap around a distance is
    double Gap(double s) const {
        const auto [a, b] = Around(s);
        return b.s - a.s;
    }
};

//@own: path building
void LineTo(GlyphPath& path, const Point& p) { path.kinds.push_back(ElementKind::Line), path.points.push_back(p); }
//@own: path building
void CubicTo(GlyphPath& path, const Point& a, const Point& b, const Point& c) { path.kinds.push_back(ElementKind::Cubic), path.points.insert(path.points.end(), {a, b, c}); }

//@own: a whole outline
void Append(GlyphPath& path, const Outline& outline) {
    for (std::size_t i = 0; i < outline.points.size(); ++i) path.kinds.push_back(i == 0 ? ElementKind::Move : ElementKind::Line), path.points.push_back(outline.points[i]);
    path.kinds.push_back(ElementKind::Close);
}

// The cap over a cut, from the end of what is kept to where it goes on: squared first, so that both sides end across the stroke, then pushed on
// by what the range goes past the keyframes, then a half circle.
//@re D RenderBox RB::Path::ClipStroke::Clipper::emit_cap
void Cap(GlyphPath& path, const Point& from, const Point& to, const Point& heading, const Point& past) {
    const double ahead = (to.x - from.x) * heading.x + (to.y - from.y) * heading.y;
    const Point a = Along(ahead > 0.0 ? Along(from, heading, ahead) : from, past, 1.0), b = Along(ahead > 0.0 ? to : Along(to, heading, -ahead), past, 1.0);
    LineTo(path, a);
    if (const double r = Distance(a, b) * 0.5; r > 0.0) {
        const Point across = Direction(a, b), top = Along(Along(a, across, r), heading, r);
        CubicTo(path, Along(a, heading, kKappa * r), Along(top, across, -kKappa * r), top);
        CubicTo(path, Along(top, across, kKappa * r), Along(b, heading, kKappa * r), b);
    }
    LineTo(path, to);
}

struct Run {
    double begin, end;
};

// What of a stroke's outline is within the range, a bound at or past the keyframes' own end cutting nothing.
//@re D RenderBox RB::Path::ClipStroke::Clipper::clip_segment
std::vector<Run> RunsOf(const Progress& progress, std::optional<double> low, std::optional<double> high) {
    std::vector<double> stops{0.0, progress.length};
    for (const Progress::Place& place : progress.places) stops.push_back(std::clamp(place.s, 0.0, progress.length));
    std::ranges::sort(stops);
    std::vector<Run> runs;
    const double tiny = 1e-9 * progress.length;
    for (std::size_t i = 0; i + 1 < stops.size(); ++i) {
        const double a = stops[i], b = stops[i + 1];
        if (b - a <= tiny) continue;
        const auto gap = progress.Around((a + b) * 0.5);
        const double pa = Progress::Mix(gap, a), pb = Progress::Mix(gap, b);
        double t0 = 0.0, t1 = 1.0;
        const auto keep = [&](double bound, bool above) {
            if (pa == pb) return void(t1 = above == (pa > bound) && pa != bound ? t1 : -1.0);
            const double t = (bound - pa) / (pb - pa);
            if (above == (pb > pa)) t0 = std::max(t0, t);
            else t1 = std::min(t1, t);
        };
        if (low) keep(*low, true);
        if (high) keep(*high, false);
        if ((t1 - t0) * (b - a) <= tiny) continue;
        const Run run{a + t0 * (b - a), a + t1 * (b - a)};
        if (!runs.empty() && run.begin - runs.back().end <= tiny) runs.back().end = run.end;
        else runs.push_back(run);
    }
    // One that ends where the outline does goes on at its start.
    if (runs.size() > 1 && runs.front().begin <= tiny && runs.back().end >= progress.length - tiny)
        runs.back().end = progress.length + runs.front().end, runs.erase(runs.begin());
    return runs;
}

//@re D RenderBox RB::Path::ClipStroke::Transform::emit
void Clip(GlyphPath& path, const Stroke& stroke, double begin, double end) {
    const Outline& outline = stroke.outline;
    if (outline.points.size() < 2 || outline.length <= 0.0) return;
    if (stroke.marks.empty()) return Append(path, outline);
    // Two strokes that leave from one line across them: each side of it an outline of its own, closed by that line.
    //@re D RenderBox RB::Path::ClipStroke::Transform::emit_bisections
    if (const auto cut = std::ranges::find(stroke.marks, true, &Mark::bisection); cut != stroke.marks.end()) {
        const double slack = 1e-6 * outline.length;
        for (const auto& [from, to] : {std::pair{cut->s0, cut->s1}, std::pair{cut->s1, cut->s0}}) {
            const double by = outline.Wrap(to - from);
            Stroke half;
            for (const Point& p : outline.Part(from, by)) half.outline.Add(p);
            half.outline.Finish();
            for (auto mark = stroke.marks.begin(); mark != stroke.marks.end(); ++mark) {
                if (mark == cut) {
                    half.marks.push_back({0.0, by, mark->progress, false});
                    continue;
                }
                const auto place = [&](double s) -> std::optional<double> {
                    s = outline.Wrap(s - from);
                    return s <= by + slack ? std::optional(std::min(s, by)) : s >= outline.length - slack ? std::optional(0.0) : std::nullopt;
                };
                const std::optional<double> s0 = place(mark->s0), s1 = place(mark->s1);
                if (s0 || s1) half.marks.push_back({s0 ? *s0 : *s1, s1 ? *s1 : *s0, mark->progress, mark->bisection && s0 && s1});
            }
            Clip(path, half, begin, end);
        }
        return;
    }
    const Progress progress(stroke);
    if (std::max(begin, progress.least) >= std::min(end, progress.most)) return;
    std::optional<double> low, high;
    if (progress.least == 0.0 ? std::abs(begin) >= kNear : begin >= progress.least + kNear) low = std::clamp(begin, progress.least, progress.most);
    if (progress.most == 1.0 ? std::abs(end - 1.0) >= kNear : end <= progress.most - kNear) high = std::clamp(end, progress.least, progress.most);
    if (!low && !high) return Append(path, outline);
    const std::vector<Run> runs = RunsOf(progress, low, high);
    if (runs.empty()) return;
    if (runs.size() == 1 && runs.front().end - runs.front().begin >= outline.length * (1.0 - 1e-9)) return Append(path, outline);
    path.kinds.push_back(ElementKind::Move), path.points.push_back(outline.At(runs.front().begin));
    for (std::size_t i = 0; i < runs.size(); ++i) {
        const std::vector<Point> kept = outline.Part(runs[i].begin, runs[i].end - runs[i].begin);
        for (std::size_t k = 1; k < kept.size(); ++k) LineTo(path, kept[k]);
        const double out = outline.Wrap(runs[i].end), in = outline.Wrap(runs[(i + 1) % runs.size()].begin);
        const Point leaving = outline.Heading(out, true), entering = outline.Heading(in, false), back{-entering.x, -entering.y};
        const bool atEnd = high && (!low || std::abs(Progress::Mix(progress.Around(out), out) - *high) <= std::abs(Progress::Mix(progress.Around(out), out) - *low));
        // What the range asks past the last or before the first of the progress moves the cap on.
        const double over = atEnd ? (*high >= 1.0 ? end - *high : 0.0) : low && *low <= 0.0 ? *low - begin : 0.0;
        Point past{};
        if (over > kNear) past = Along({}, Direction({}, {leaving.x + back.x, leaving.y + back.y}), progress.speed * over);
        Cap(path, outline.At(out), outline.At(in), progress.Gap(in) < progress.Gap(out) ? leaving : back, past);
    }
    path.kinds.push_back(ElementKind::Close);
}

// Where a place of a keyframe lies: the element and the part of it.
struct ElementPlace {
    std::size_t element;
    double part;
};

// As CoreUI finds the two, by one walk from the lower subpath to the higher.
//@re D CoreUI -[CUIVectorGlyphMutator convertDistance0:distance1:elementIndex0Out:distance0Out:elementIndex1Out:distance1Out:subpath0:subpath1:data:]
bool PlacesOf(const StrokeKeyframe& keyframe, std::size_t subpath0, std::size_t subpath1, const PathLengths& lengths, std::array<ElementPlace, 2>& places) {
    const std::array<double, 2> along{(keyframe.d0 - std::floor(keyframe.d0)) * lengths.subpaths[subpath0], (keyframe.d1 - std::floor(keyframe.d1)) * lengths.subpaths[subpath1]};
    std::array<bool, 2> found{};
    for (std::size_t i = 0; i < lengths.elements.size(); ++i) {
        const PathLengths::Element& element = lengths.elements[i];
        if (element.subpath < std::min(subpath0, subpath1)) continue;
        for (std::size_t k = 0; k < 2; ++k)
            if (!found[k] && element.begin + element.length > along[k]) places[k] = {i, (along[k] - element.begin) / element.length}, found[k] = true;
        if (element.subpath > std::max(subpath0, subpath1)) break;
    }
    return found[0] && found[1];
}

} // namespace

//@re D CoreUI +[NSData(ClipStrokeKeyframes) encodedClipStrokeKeyframesFromString:subpathOffset:]
bool ReadStrokeKeyframes(std::span<const double> values, std::vector<StrokeKeyframe>* keyframes) {
    if (values.size() % 4 != 1 || values.front() != 0.0) return false;
    keyframes->clear();
    for (std::size_t i = 1; i < values.size(); i += 4)
        keyframes->push_back({static_cast<std::uint32_t>(values[i]), static_cast<float>(values[i + 1]), static_cast<float>(values[i + 2]), static_cast<float>(values[i + 3])});
    return true;
}

// A move has no length, and a close the line back to the start.
//@re D CoreUI -[CUIVectorGlyphPath computeLengthData]
PathLengths MeasurePath(const GlyphPath& path) {
    PathLengths lengths;
    double gone = 0.0;
    Walk(path, [&](ElementKind kind, const Point& a, const Point& b, const Point& c, const Point& d) {
        double length = kind == ElementKind::Line || kind == ElementKind::Close ? Distance(a, d) : 0.0;
        if (kind == ElementKind::Quad || kind == ElementKind::Cubic) {
            Point last = a;
            for (int i = 1; i <= kChords; ++i) {
                const Point to = CubicAt(a, b, c, d, static_cast<double>(i) / kChords);
                length += Distance(last, to), last = to;
            }
        }
        lengths.elements.push_back({lengths.subpaths.size(), gone, length});
        gone += length;
        if (kind == ElementKind::Close) lengths.subpaths.push_back(std::exchange(gone, 0.0));
    });
    return lengths;
}

//@re D CoreUI -[CUIVectorGlyphMutator clipStrokeKeyframesForPath:scalars:]
std::vector<StrokeKeyframe> MixStrokeKeyframes(std::span<const StrokeKeyframe> regular, std::span<const StrokeKeyframe> ultralight,
                                               std::span<const StrokeKeyframe> black, const GlyphPath& regularPath, const GlyphPath& ultralightPath,
                                               const GlyphPath& blackPath, const GlyphPath& mixedPath, double ultralightWeight, double blackWeight) {
    if (regular.empty() || regular.size() != ultralight.size() || regular.size() != black.size()) return {};
    const PathLengths masters[3] = {MeasurePath(regularPath), MeasurePath(ultralightPath), MeasurePath(blackPath)}, mixed = MeasurePath(mixedPath);
    std::vector<StrokeKeyframe> result;
    for (std::size_t i = 0; i < regular.size(); ++i) {
        const std::array<std::size_t, 2> subpaths{static_cast<std::size_t>(regular[i].d0), static_cast<std::size_t>(regular[i].d1)};
        if (std::max(subpaths[0], subpaths[1]) >= mixed.subpaths.size()) return {};
        // Each master's two places, on the mixed path.
        double along[3][2];
        for (std::size_t m = 0; m < 3; ++m) {
            std::array<ElementPlace, 2> places{};
            if (!PlacesOf((m == 0 ? regular : m == 1 ? ultralight : black)[i], subpaths[0], subpaths[1], masters[m], places)) return {};
            for (std::size_t k = 0; k < 2; ++k) along[m][k] = mixed.elements[places[k].element].begin + mixed.elements[places[k].element].length * places[k].part;
        }
        StrokeKeyframe keyframe = regular[i];
        keyframe.progress = static_cast<float>(regular[i].progress + ultralightWeight * (ultralight[i].progress - regular[i].progress) + blackWeight * (black[i].progress - regular[i].progress));
        for (std::size_t k = 0; k < 2; ++k) {
            const double length = mixed.subpaths[subpaths[k]];
            // The shorter way around from the regular's place.
            const auto way = [&](double to) {
                const double d = to - along[0][k];
                return std::abs(d) <= length - std::abs(d) ? d : d > 0.0 ? d - length : d + length;
            };
            double s = along[0][k] + ultralightWeight * way(along[1][k]) + blackWeight * way(along[2][k]);
            s = s < 0.0 ? s + length : s >= length ? s - length : s;
            (k == 0 ? keyframe.d0 : keyframe.d1) = static_cast<float>(static_cast<double>(subpaths[k]) + (length > 0.0 ? s / length : 0.0));
        }
        result.push_back(keyframe);
    }
    return result;
}

//@own: what is drawn of the kinds of keyframes
bool StrokeClippable(const GlyphPath& path, std::span<const StrokeKeyframe> keyframes) {
    const auto subpaths = static_cast<float>(std::ranges::count(path.kinds, ElementKind::Move));
    return !keyframes.empty() && std::ranges::all_of(keyframes, [&](const StrokeKeyframe& k) {
        return (k.flags & ~StrokeKeyframe::Bisection) == 0 && std::floor(k.d0) == std::floor(k.d1) && k.d0 >= 0.0f && k.d0 < subpaths;
    });
}

//@re D RenderBox RB::Path::ClipStroke::Transform::make_keyframes
double StrokeLength(const GlyphPath& path, std::span<const StrokeKeyframe> keyframes) {
    double longest = 0.0;
    for (const Stroke& stroke : StrokesOf(path, keyframes))
        if (!stroke.marks.empty() && stroke.outline.length > 0.0) longest = std::max(longest, Progress(stroke).speed);
    return longest;
}

//@re D RenderBox RB::Path::ClipStroke::Transform::Transform
GlyphPath ClipStroke(const GlyphPath& path, std::span<const StrokeKeyframe> keyframes, double begin, double end) {
    if (keyframes.empty() || (begin == 0.0 && end == 1.0)) return path;
    GlyphPath clipped;
    if (end <= 0.0 || begin >= 1.0 || end <= begin) return clipped;
    for (const Stroke& stroke : StrokesOf(path, keyframes)) Clip(clipped, stroke, begin, end);
    return clipped;
}

} // namespace Glassier::Symbol
