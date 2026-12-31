#pragma once

#include <Glassier/Types.h>

#include <algorithm>

namespace Glassier::Runtime {

// What scaleEffect(_:anchor:), rotationEffect(_:anchor:) and rotation3DEffect(_:axis:anchor:anchorZ:perspective:) do to the points of what they are
// around: x' = (a x + c y + tx) / w, y' = (b x + d y + ty) / w, with w = g x + h y + i, which is 1 but in perspective, and positive in front of the eye.
struct DrawTransform {
    double a = 1.0, b = 0.0, c = 0.0, d = 1.0, tx = 0.0, ty = 0.0, g = 0.0, h = 0.0, i = 1.0;
    bool operator==(const DrawTransform&) const = default;

    constexpr bool Perspective() const { return g != 0.0 || h != 0.0; }
    constexpr Point operator()(Point p) const {
        const double w = g * p.x + h * p.y + i, k = w == 0.0 ? 1.0 : 1.0 / w;
        return {(a * p.x + c * p.y + tx) * k, (b * p.x + d * p.y + ty) * k};
    }
    // This one after another: what is inside goes first.
    constexpr DrawTransform After(const DrawTransform& n) const {
        return {a * n.a + c * n.b + tx * n.g, b * n.a + d * n.b + ty * n.g, a * n.c + c * n.d + tx * n.h, b * n.c + d * n.d + ty * n.h,
                a * n.tx + c * n.ty + tx * n.i, b * n.tx + d * n.ty + ty * n.i, g * n.a + h * n.b + i * n.g, g * n.c + h * n.d + i * n.h, g * n.tx + h * n.ty + i * n.i};
    }
    // The same about another point than the origin.
    constexpr DrawTransform About(Point at) const { return Moving(at.x, at.y).After(*this).After(Moving(-at.x, -at.y)); }
    // The way back; one without any leaves the point alone.
    constexpr DrawTransform Inverse() const {
        const double whole = a * (d * i - ty * h) - c * (b * i - ty * g) + tx * (b * h - d * g);
        if (whole == 0.0) return {};
        const double k = 1.0 / whole;
        return {(d * i - ty * h) * k, (ty * g - b * i) * k, (tx * h - c * i) * k, (a * i - tx * g) * k, (c * ty - tx * d) * k, (tx * b - a * ty) * k,
                (b * h - d * g) * k, (c * g - a * h) * k, (a * d - b * c) * k};
    }
    // The rectangle around a transformed one.
    constexpr Rect Around(const Rect& r) const {
        const Point p[] = {(*this)({r.x, r.y}), (*this)({r.x + r.width, r.y}), (*this)({r.x, r.y + r.height}), (*this)({r.x + r.width, r.y + r.height})};
        const double left = std::min({p[0].x, p[1].x, p[2].x, p[3].x}), top = std::min({p[0].y, p[1].y, p[2].y, p[3].y});
        return {left, top, std::max({p[0].x, p[1].x, p[2].x, p[3].x}) - left, std::max({p[0].y, p[1].y, p[2].y, p[3].y}) - top};
    }

private:
    static constexpr DrawTransform Moving(double x, double y) { return {1.0, 0.0, 0.0, 1.0, x, y}; }
};

} // namespace Glassier::Runtime
