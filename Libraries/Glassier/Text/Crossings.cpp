#include <Glassier/Text/Crossings.h>

#include <Glassier/Text/Outline.h>

#include "../Platform/Icu.h"
#include "Utf8.h"

#include <algorithm>
#include <cmath>
#include <compare>
#include <cstddef>
#include <numbers>
#include <optional>
#include <string>

namespace Glassier::Text {

namespace {

constexpr double kTiny = 1e-10;

struct Intersection {
    enum Type : unsigned { Down, Within, Up };   // the outline goes down through the edge, has a point in the band, goes up through the edge
    double x = 0.0;
    unsigned type = Within, side = 0, below = 0;   // the low edge or the high one; the stretch of the outline past the low edge it is an end of
    auto operator<=>(const Intersection&) const = default;
};

// The places from 0 to 1 where a line or a cubic has a height, y up.
//@re D CoreText GetInterceptsAtY
std::vector<double> InterceptsAt(std::span<const Point> p, double y) {
    std::vector<double> at;
    const auto quadratic = [&](double a, double b, double c) {
        if (std::fabs(a) < kTiny) {
            if (std::fabs(b) >= kTiny) at.push_back(-c / b);
            return;
        }
        const double under = b * b - 4.0 * a * c;
        if (under < 0.0) return;
        const double root = std::sqrt(under);
        at = {(-b - root) / (2.0 * a), (-b + root) / (2.0 * a)};
        std::ranges::sort(at);
    };
    if (p.size() == 2) {
        const double from = p[0].y, to = p[1].y;
        if ((from >= y || to <= y) && (from <= y || to >= y)) return {};
        return {(y - from) / (to - from)};
    }
    const double a = p[2].y * -3.0 - (p[0].y - p[1].y * 3.0) + p[3].y, b = p[1].y * -6.0 + p[0].y * 3.0 + p[2].y * 3.0, c = p[1].y * 3.0 + p[0].y * -3.0, d = p[0].y - y;
    if (std::fabs(a) < kTiny) {
        quadratic(b, c, d);
    } else {
        const double e = b / a, f = c / a, g = d / a, q = (f * -3.0 + e * e) / 9.0, r = (e * (e + e) * e - f * (e * 9.0) + g * 27.0) / 54.0, under = r * r - q * (q * q);
        if (under >= 0.0) {
            const double root = std::sqrt(under);
            at = {std::cbrt(root - r) + std::cbrt(-r - root) + e / -3.0};
        } else {
            const double angle = std::acos(r / std::pow(q, 1.5)), wide = std::sqrt(q) * -2.0;
            for (const double turn : {0.0, 2.0 * std::numbers::pi, -2.0 * std::numbers::pi}) at.push_back(e / -3.0 + wide * std::cos((angle + turn) / 3.0));
            std::ranges::sort(at);
        }
    }
    std::erase_if(at, [](double t) { return !(t >= 0.0 && t <= 1.0); });
    return at;
}

//@own: a line's or a cubic's x, and which way its y goes there
std::pair<double, double> Along(std::span<const Point> p, double t) {
    const double u = 1.0 - t;
    if (p.size() == 2) return {p[0].x * u + p[1].x * t, p[1].y - p[0].y};
    return {p[0].x * u * u * u + p[1].x * 3.0 * u * u * t + p[2].x * 3.0 * u * t * t + p[3].x * t * t * t,
            3.0 * ((p[1].y - p[0].y) * u * u + (p[2].y - p[1].y) * 2.0 * u * t + (p[3].y - p[2].y) * t * t)};
}

// What the outline has told so far, y up.
struct Observer {
    double low, high;
    Point first = {}, last = {};
    unsigned count = 0, current = 0, opening = 0;   // the stretches past the low edge: how many, the one the outline is in, and the one its contour began in
    std::vector<Intersection> met = {};

    //@re D CoreText `anonymous namespace'::PathObserver::CleanUpAfterUnclosedSubpath()
    void CleanUp() {
        if (current != 0 || opening != 0)
            for (Intersection& one : met)
                if (one.below != 0 && (one.below == opening || one.below == current)) one.below = 0;
        current = opening = 0, first = last = {};
    }
    //@re D CoreText TDecorationRun::CalculateGlyphIntersections(CGAffineTransform, TRun const&, double, double, std::vector<CGRect>&, std::function<void (double, double)> const&) const::$_1::__invoke(void*, CGPathElement const*)
    void Move(Point to) {
        CleanUp();
        first = last = to;
        if (to.y < low + kTiny) current = opening = ++count;
        if (low < to.y && to.y < high) met.push_back({to.x, Intersection::Within});
    }
    //@re D CoreText TDecorationRun::CalculateGlyphIntersections(CGAffineTransform, TRun const&, double, double, std::vector<CGRect>&, std::function<void (double, double)> const&) const::$_1::__invoke(void*, CGPathElement const*)
    void Curve(std::span<const Point> to) {
        std::vector<Point> points{last};
        points.insert(points.end(), to.begin(), to.end());
        const auto [least, most] = std::ranges::minmax(points, {}, &Point::y);
        const Point end = points.back();
        if (low < end.y && end.y < high) met.push_back({end.x, Intersection::Within});
        if (least.y <= low && low <= most.y)
            for (const double t : InterceptsAt(points, low + kTiny)) {
                const unsigned below = current != 0 ? current : ++count;
                current = current != 0 ? 0 : below;
                const auto [x, way] = Along(points, t);
                met.push_back({x, way >= 0.0 ? Intersection::Up : Intersection::Down, 0, below});
            }
        if (least.y <= high && high <= most.y)
            for (const double t : InterceptsAt(points, high + kTiny)) {
                const auto [x, way] = Along(points, t);
                met.push_back({x, way >= 0.0 ? Intersection::Up : Intersection::Down, 1, 0});
            }
        last = end;
    }
    //@re D CoreText TDecorationRun::CalculateGlyphIntersections(CGAffineTransform, TRun const&, double, double, std::vector<CGRect>&, std::function<void (double, double)> const&) const::$_1::__invoke(void*, CGPathElement const*)
    void Close() {
        Curve({&first, 1});
        first = last = {};
        if (opening == 0) return;
        if (opening != current)
            for (std::size_t i = met.size(); i-- > 0;)
                if (met[i].below == current) {
                    met[i].below = opening;
                    break;
                }
        current = opening = 0;
    }
};

//@re D CoreText TDecorationRun::CalculateGlyphIntersections(CGAffineTransform, TRun const&, double, double, std::vector<CGRect>&, std::function<void (double, double)> const&) const
bool IsWhole(char32_t c) {
    UErrorCode status = U_ZERO_ERROR;
    const UScriptCode script = uscript_getScript(static_cast<UChar32>(c), &status);
    return script == USCRIPT_HANGUL || script == USCRIPT_HAN || script == USCRIPT_KATAKANA;
}

} // namespace

// The outline is gone through from the left with its windings about both edges: a place begins where either is not zero and ends where both are, and is not
// told while a stretch past the low edge that began in it goes on.
//@re D CoreText TDecorationRun::CalculateGlyphIntersections(CGAffineTransform, TRun const&, double, double, std::vector<CGRect>&, std::function<void (double, double)> const&) const
std::vector<std::pair<double, double>> GlyphCrossings(std::span<const Material::PathSegment> glyph, double high, double low) {
    using Kind = Material::PathSegment::Kind;
    Observer observer{-low, -high};
    bool open = false;
    for (const Material::PathSegment& segment : glyph) {
        Point p[3];
        for (int i = 0; i < 3; ++i) p[i] = {segment.p[i].x, -segment.p[i].y};
        if (segment.kind == Kind::Move) {
            if (open) observer.Close();
            observer.Move(p[0]), open = true;
        } else {
            observer.Curve({p, segment.kind == Kind::Line ? 1u : 3u});
        }
    }
    if (open) observer.Close();
    std::vector<Intersection>& met = observer.met;
    std::ranges::sort(met);

    std::vector<std::pair<double, double>> places;
    std::vector<bool> past(observer.count + 1);
    std::optional<double> from, to;
    int windings[2] = {}, going = 0;
    for (const Intersection& one : met) {
        const bool was = windings[0] != 0 || windings[1] != 0;
        if (one.type != Intersection::Within) windings[one.side] += one.type == Intersection::Down ? 1 : -1;
        const bool is = windings[0] != 0 || windings[1] != 0, whole = from && to;
        if (is && !was) {
            if (whole && going == 0) places.emplace_back(*from, *to);
            if (!whole || going == 0) from = one.x;
            if (whole) to.reset();
        } else if (was && !is) {
            to = one.x;
        } else if (!was && !is && one.type == Intersection::Within) {
            if (whole && going == 0) places.emplace_back(*from, *to);
            if (!whole || going == 0) from = one.x;
            to = one.x;
        }
        if (one.below != 0) {
            past[one.below] = !past[one.below];
            going += past[one.below] ? 1 : -1;
        }
    }
    if (from && to) places.emplace_back(*from, *to);
    return places;
}

//@re D CoreText TDecorationRun::CalculateGlyphIntersections(CGAffineTransform, TRun const&, double, double, std::vector<CGRect>&, std::function<void (double, double)> const&) const
std::vector<std::pair<double, double>> LineCrossings(FontFace& face, std::string_view utf8, const ShapedLine& line, double pointSize, double high, double low) {
    std::vector<std::pair<double, double>> places;
    const std::string text(utf8);
    double pen = 0.0;
    for (const ShapedGlyph& glyph : line.glyphs) {
        const double x = pen * pointSize / face.UnitsPerEm();
        pen += glyph.advance;
        std::size_t at = glyph.cluster;
        if (at < text.size() && IsWhole(NextCharacter(text, at))) continue;
        const std::vector<std::pair<double, double>> own = GlyphCrossings(LinePath(face, {{glyph}}, pointSize, {x, 0.0}), high, low);
        places.insert(places.end(), own.begin(), own.end());
    }
    return places;
}

//@re D CoreText TDecorationRun::DrawLine<TRun const*>(CGContext*, CGPoint, TRun const*, TRun const*, CGPoint, CGPoint, double const*, unsigned long) const
std::vector<std::pair<double, double>> PartedLine(const std::vector<std::pair<double, double>>& crossings, double width, double thick) {
    std::vector<std::pair<double, double>> parts;
    double at = 0.0;
    const auto draw = [&](double to) {
        if (to - at > thick * 0.75) parts.emplace_back(at, to);
    };
    for (const auto& [from, to] : crossings) {
        draw(from - thick);
        at = to + thick;
    }
    draw(width);
    return parts;
}

} // namespace Glassier::Text
