#include <Glassier/Material/PopoverPath.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace Glassier::Material {

namespace {

// The unit corner tables (CoreGraphics 0x1825f2f18 and 0x1825f2f68).
constexpr std::array<double, 10> kContinuous = {1.528665, 1.08849, 0.868407, 0.631494, 0.372824, 0.16906, 0.0749114, 0.0, 0.0, 0.0};
constexpr std::array<double, 10> kCircular = {1.0,
                                              0.87326023552685617,
                                              0.74767568857413658,
                                              0.62993376642592469,
                                              0.37476586421208946,
                                              0.17263992142896209,
                                              0.070994627158541324,
                                              0.024092519875899457,
                                              0.0,
                                              0.0};

Point Add(Point a, Point b) { return {a.x + b.x, a.y + b.y}; }
Point Sub(Point a, Point b) { return {a.x - b.x, a.y - b.y}; }
Point Mul(Point a, double k) { return {a.x * k, a.y * k}; }
double Dot(Point a, Point b) { return a.x * b.x + a.y * b.y; }
double Length(Point a) { return std::hypot(a.x, a.y); }

// The path being appended to: a line where the next piece starts more than a thousandth away, then the curve.
struct Contour {
    std::vector<PathSegment> out;
    Point at{};
    void Append(const Cubic& c) {
        using K = PathSegment::Kind;
        if (out.empty()) out.push_back({K::Move, {c.p0, {}, {}}});
        else if (const Point gap = Sub(at, c.p0); Dot(gap, gap) > 0.000001) out.push_back({K::Line, {c.p0, {}, {}}});
        out.push_back({K::Cubic, {c.c1, c.c2, c.p3}});
        at = c.p3;
    }
};

} // namespace

// 0x1821f2750..0x1821f2c28: the blend of each axis toward the circular table by clamp((side / 2 / radius - 1.52866) / -0.52866, 0, 1),
// A the width's array and B the height's, mixed in the control points as compiled.
//@re D CoreGraphics CG::Path::append_continuous_rounded_rect
std::array<Cubic, 12> CGContinuousRoundedRectCubics(Rect rect, double cw, double ch) {
    const double x = rect.x, y = rect.y, xR = rect.x + rect.width, yT = rect.y + rect.height;
    const double th = std::clamp((rect.height * 0.5 / ch + -1.52866) / -0.52866, 0.0, 1.0);
    const double tw = std::clamp((rect.width * 0.5 / cw + -1.52866) / -0.52866, 0.0, 1.0);
    std::array<double, 10> A{}, B{};
    for (std::size_t k = 0; k < 10; ++k) {
        A[k] = kContinuous[k] * (1.0 - tw) + kCircular[k] * tw;
        B[k] = kContinuous[k] * (1.0 - th) + kCircular[k] * th;
    }
    const Point start{x + cw * B[9], y + ch * B[0]};
    std::array<Cubic, 12> c{};
    c[0] = {start, {x + cw * B[8], y + ch * B[1]}, {x + cw * B[7], y + ch * B[2]}, {x + cw * B[6], y + ch * B[3]}};
    c[1] = {c[0].p3, {x + cw * B[5], y + ch * B[4]}, {x + cw * A[4], y + ch * B[5]}, {x + cw * A[3], y + ch * A[6]}};
    c[2] = {c[1].p3, {x + cw * A[2], y + ch * A[7]}, {x + cw * A[1], y + ch * A[8]}, {x + cw * A[0], y + ch * A[9]}};
    c[3] = {{xR - cw * A[0], y + ch * A[9]}, {xR - cw * A[1], y + ch * A[8]}, {xR - cw * A[2], y + ch * A[7]}, {xR - cw * A[3], y + ch * A[6]}};
    c[4] = {c[3].p3, {xR - cw * A[4], y + ch * A[5]}, {xR - cw * A[5], y + ch * B[4]}, {xR - cw * B[6], y + ch * B[3]}};
    c[5] = {c[4].p3, {xR - cw * B[7], y + ch * B[2]}, {xR - cw * B[8], y + ch * B[1]}, {xR - cw * B[9], y + ch * B[0]}};
    c[6] = {{xR - cw * B[9], yT - ch * B[0]}, {xR - cw * B[8], yT - ch * B[1]}, {xR - cw * B[7], yT - ch * B[2]}, {xR - cw * B[6], yT - ch * B[3]}};
    c[7] = {c[6].p3, {xR - cw * B[5], yT - ch * B[4]}, {xR - cw * A[4], yT - ch * B[5]}, {xR - cw * A[3], yT - ch * A[6]}};
    c[8] = {c[7].p3, {xR - cw * A[2], yT - ch * A[7]}, {xR - cw * A[1], yT - ch * A[8]}, {xR - cw * A[0], yT - ch * A[9]}};
    c[9] = {{x + cw * A[0], yT - ch * A[9]}, {x + cw * A[1], yT - ch * A[8]}, {x + cw * A[2], yT - ch * A[7]}, {x + cw * A[3], yT - ch * A[6]}};
    c[10] = {c[9].p3, {x + cw * A[4], yT - ch * A[5]}, {x + cw * A[5], yT - ch * B[4]}, {x + cw * B[6], yT - ch * B[3]}};
    c[11] = {c[10].p3, {x + cw * B[7], yT - ch * B[2]}, {x + cw * B[8], yT - ch * B[1]}, {x + cw * B[9], yT - ch * B[0]}};
    return c;
}

// The centre at radius / tan(interior / 2) from the corner along each tangent; add_arc_relative: a cubic for each full quarter with
// kappa 0.5522847498 (0x18261f4f8), then one for a remainder above 1e-8 with 4 (1 - cos(t / 2)) / (3 sin(t / 2)).
//@re D CoreGraphics CG::Path::add_arc_to_point
std::vector<Cubic> CGArcToPoint(Point from, Point t1, Point t2, double radius) {
    const Point v1 = Sub(from, t1), v2 = Sub(t2, t1);
    const Point u1 = Mul(v1, 1.0 / Length(v1)), u2 = Mul(v2, 1.0 / Length(v2));
    const double interior = std::acos(std::clamp(Dot(u1, u2), -1.0, 1.0));
    const double tangent = radius / std::tan(interior * 0.5);
    const Point start = Add(t1, Mul(u1, tangent));
    const Point bisector = Add(u1, u2);
    const Point centre = Add(t1, Mul(bisector, radius / std::sin(interior * 0.5) / Length(bisector)));
    const double turn = std::numbers::pi - interior;
    // The way round: the side of the first tangent the second one leaves on.
    const double sign = (u1.x * u2.y - u1.y * u2.x) < 0.0 ? 1.0 : -1.0;
    double angle = std::atan2(start.y - centre.y, start.x - centre.x);
    std::vector<Cubic> out;
    const auto piece = [&](double sweep, double kappa) {
        const Point s{centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle)};
        const Point ts{-std::sin(angle) * sign, std::cos(angle) * sign};
        angle += sweep * sign;
        const Point e{centre.x + radius * std::cos(angle), centre.y + radius * std::sin(angle)};
        const Point te{-std::sin(angle) * sign, std::cos(angle) * sign};
        out.push_back({out.empty() ? start : out.back().p3, Add(s, Mul(ts, kappa * radius)), Sub(e, Mul(te, kappa * radius)), e});
    };
    double left = turn;
    while (left >= std::numbers::pi * 0.5) piece(std::numbers::pi * 0.5, 0.55228474979999997), left -= std::numbers::pi * 0.5;
    if (left > 1.0e-8) piece(left, 4.0 * (1.0 - std::cos(left * 0.5)) / (3.0 * std::sin(left * 0.5)));
    return out;
}

// A cubic from S's start to R's end, leaving along S's first tangent and arriving along R's last, each scaled by the distance between
// the two ends over its old chord.
//@re D CoreUI sub_18F2FDE5C
static Cubic JoinCubic(const Cubic& R, const Cubic& S) {
    const double d = Length(Sub(R.p3, S.p0));
    const double sChord = Length(Sub(S.p3, S.p0)), rChord = Length(Sub(R.p3, R.p0));
    const double k1 = sChord == 0.0 ? 1.0 : d / sChord, k2 = rChord == 0.0 ? 1.0 : d / rChord;
    return {S.p0, Add(S.p0, Mul(Sub(S.c1, S.p0), k1)), Add(R.p3, Mul(Sub(R.c2, R.p3), k2)), R.p3};
}

// _CUICreateNewPopoverPathWithArrowPosition's clamp of the position, then sub_18F2FCFBC: the body inset by the arrow's height, its
// radius min(radius, floor(min(w, h) / 2) - 1), the arrow's three arcs placed on its side, and the weld: the body's twelve cubics
// turned so the corner before the arrow comes first, the first corner curve whose end passes the arrow's first point replaced with the
// first fillet by one cubic, and the same from the other end. CoreUI works with y up; the frame here is y down, so it is built upside
// down and turned over. That AppKit's edge code is the path's (the direction key's map) is the note's inference.
//@re D CoreUI sub_18F2FCFBC
std::vector<PathSegment> PopoverPath(Rect frame, PopoverEdge edge, double position, double w, double h, double radius) {
    using K = PathSegment::Kind;
    const bool arrow = edge != PopoverEdge::None;
    const int e = static_cast<int>(edge);
    const double fW = frame.width, fH = frame.height;
    const Rect body{h, h, fW - 2.0 * h, fH - 2.0 * h};
    if (!(body.width > 0.0) || !(body.height > 0.0)) return {};
    const double r = std::min(radius, std::floor(std::min(body.width, body.height) * 0.5) - 1.0);
    if (!(r > 0.0)) throw std::logic_error("NOT VERIFIED: a popover whose body has no room for a corner (CoreUI's rect body)");
    const std::array<Cubic, 12> cubics = CGContinuousRoundedRectCubics(body, r, r);
    // Up to the frame's own space, y down.
    const auto place = [&](Point p) { return Point{frame.x + p.x, frame.y + fH - p.y}; };
    std::vector<PathSegment> out;
    if (!arrow) {
        out.push_back({K::Move, {place(cubics[0].p0), {}, {}}});
        for (std::size_t i = 0; i < 12; ++i) {
            if (i % 3 == 0 && i != 0) out.push_back({K::Line, {place(cubics[i].p0), {}, {}}});
            out.push_back({K::Cubic, {place(cubics[i].c1), place(cubics[i].c2), place(cubics[i].p3)}});
        }
        out.push_back({K::Line, {place(cubics[0].p0), {}, {}}});
        return out;
    }

    // The position along the side, in CoreUI's axes: from minX for the bottom and top sides, from minY (the bottom) for the others.
    const bool vertical = e % 2 == 0;
    const double length = vertical ? fH : fW;
    double pos = vertical ? fH - position : position;
    pos = length < w ? length * 0.5 : std::min(std::max(pos, w * 0.5), length - w * 0.5);

    // The arrow in its own frame: the side at x = 0, the tip toward -x.
    const double a = w * 0.5 - 0.08 * h;
    std::vector<Cubic> A;
    Point at{0.0, w * 0.5 + 1.0};
    bool first = true;
    const auto arc = [&](Point t1, Point t2, double radiusOf) {
        const std::vector<Cubic> pieces = CGArcToPoint(at, t1, t2, radiusOf);
        // The line to the arc's start is an element, but for the first one, whose start has no element before it.
        if (!first) A.push_back({at, at, pieces.front().p0, pieces.front().p0});
        first = false;
        A.insert(A.end(), pieces.begin(), pieces.end());
        at = pieces.back().p3;
    };
    arc({0.0, a}, {-h, 0.0}, 0.6 * h);
    arc({-h, 0.0}, {0.0, -a}, 0.42 * h);
    arc({0.0, -a}, {0.0, -1.0 - w * 0.5}, 0.6 * h);
    const double bMinX = body.x, bMinY = body.y, bMaxX = body.x + body.width, bMaxY = body.y + body.height;
    const auto world = [&](Point l) {
        switch (e) {
        case 0: return Point{bMinX + l.x, pos + l.y};
        case 1: return Point{pos - l.y, bMinY + l.x};
        case 2: return Point{bMaxX - l.x, pos - l.y};
        default: return Point{pos + l.y, bMaxY - l.x};
        }
    };
    for (Cubic& c : A) c = {world(c.p0), world(c.c1), world(c.c2), world(c.p3)};

    std::array<Cubic, 12> R{};
    const std::size_t turn = static_cast<std::size_t>(3 * (e + 3)) % 12;
    for (std::size_t i = 0; i < 12; ++i) R[i] = cubics[(i + turn) % 12];
    const Cubic& F = A.front();
    const Cubic& L = A.back();
    Contour contour;
    // The start: the first curve of the corner before whose end is at or past the arrow's first point along the fillet's chord.
    const Point d = Sub(F.p3, F.p0);
    std::size_t k = 0;
    while (k < 3 && !(Dot(d, R[k].p3) >= Dot(d, F.p0))) ++k;
    for (std::size_t i = 0; i < k; ++i) contour.Append(R[i]);
    contour.Append(k < 3 ? JoinCubic(F, R[k]) : F);
    for (std::size_t i = 1; i + 1 < A.size(); ++i) contour.Append(A[i]);
    // The end, from the corner after's last curve down.
    const Point d2 = Sub(L.p3, L.p0);
    int j = 5;
    while (j >= 3 && !(Dot(d2, R[static_cast<std::size_t>(j)].p3) < Dot(d2, L.p0) || Dot(d2, L.p3) >= Dot(d2, R[static_cast<std::size_t>(j)].p0))) --j;
    if (j >= 3) {
        contour.Append(JoinCubic(R[static_cast<std::size_t>(j)], L));
        for (std::size_t i = static_cast<std::size_t>(j) + 1; i < 6; ++i) contour.Append(R[i]);
    } else {
        contour.Append(L);
        for (std::size_t i = 3; i < 6; ++i) contour.Append(R[i]);
    }
    for (std::size_t i = 6; i < 12; ++i) contour.Append(R[i]);
    // CoreUI leaves the subpath open; its fill closes it.
    contour.out.push_back({K::Line, {contour.out.front().p[0], {}, {}}});
    for (PathSegment& s : contour.out)
        for (Point& p : s.p) p = place(p);
    return contour.out;
}

//@re D AppKit +[NSPopoverFrame frameRectForContentRect:styleMask:]
Rect PopoverFrameForContent(Rect content, double arrowHeight) {
    const double m = std::ceil(arrowHeight);
    return {content.x - m, content.y - m, content.width + 2.0 * m, content.height + 2.0 * m};
}

} // namespace Glassier::Material
