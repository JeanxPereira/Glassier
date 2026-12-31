#include <Glassier/Components/GlassFlexGeometry.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace Glassier::Components {

namespace {

using Material::SdfEffect::FixedRoundedRect;

//@re D CoreGraphics CGAffineTransformConcat
GlassFlexMatrix Concat(const GlassFlexMatrix& t1, const GlassFlexMatrix& t2) {
    // FMUL of t2's second row by t1's, FMLA of its first row by t1's, per component pair (asm 0x181ee4dc0..0x181ee4de4).
    GlassFlexMatrix r;
    r.a = std::fma(t2.a, t1.a, t2.c * t1.b);
    r.b = std::fma(t2.b, t1.a, t2.d * t1.b);
    r.c = std::fma(t2.a, t1.c, t2.c * t1.d);
    r.d = std::fma(t2.b, t1.c, t2.d * t1.d);
    r.tx = std::fma(t2.a, t1.tx, t2.c * t1.ty) + t2.tx;
    r.ty = std::fma(t2.b, t1.tx, t2.d * t1.ty) + t2.ty;
    return r;
}

//@re D CoreGraphics CGSizeApplyAffineTransform
Size ApplyToSize(Size size, const GlassFlexMatrix& m) {
    return {std::fma(m.a, size.width, m.c * size.height), std::fma(m.b, size.width, m.d * size.height)};
}

//@own: whether the number is neither infinite nor NaN (the exponent field is not all ones)
bool Finite(double value) {
    return std::isfinite(value);
}

} // namespace

//@re D CoreGraphics CGAffineTransformIsIdentity
bool GlassFlexMatrixIsIdentity(const GlassFlexMatrix& m) {
    return m.a == 1.0 && m.b == 0.0 && m.c == 0.0 && m.d == 1.0 && m.tx == 0.0 && m.ty == 0.0;
}

//@re D SwiftUICore GlassEffectContextResolvedData.resolvedPaths
GlassFlexMatrix GlassFlexPathMatrix(const GlassFlexTransform& flex, const Rect& frame, Point anchor) {
    // a = frame origin + size * anchor (FMUL then FADD, 0x1911f39c0..0x1911f39cc), then the four matrices concatenated in the order
    // translate(-a), scale, translate(+a), translate(t) (0x1911f39dc..0x1911f3acc).
    const double ax = frame.x + frame.width * anchor.x;
    const double ay = frame.y + frame.height * anchor.y;
    GlassFlexMatrix away;
    away.tx = -ax, away.ty = -ay;
    GlassFlexMatrix scale;
    scale.a = flex.scaleX, scale.d = flex.scaleY;
    GlassFlexMatrix back;
    back.tx = ax, back.ty = ay;
    GlassFlexMatrix move;
    move.tx = flex.translateX, move.ty = flex.translateY;
    return Concat(Concat(Concat(away, scale), back), move);
}

//@re D CoreGraphics CGRectApplyAffineTransform
Rect GlassFlexApplyToRect(const Rect& rect, const GlassFlexMatrix& m) {
    if (m.b != 0.0 || m.c != 0.0) throw std::logic_error("GlassFlexApplyToRect: a matrix with rotation is not ported");
    // CGRectNull (an infinite origin) and CGRectInfinite come back as they are (asm 0x181ee4b64..0x181ee4bb8).
    const double half = -std::numeric_limits<double>::max() / 2.0;
    if (rect.x == std::numeric_limits<double>::infinity() || rect.y == std::numeric_limits<double>::infinity()) return rect;
    if (rect.x == half && rect.y == half && rect.width == std::numeric_limits<double>::max() &&
        rect.height == std::numeric_limits<double>::max())
        return rect;
    // The rectangle standardized (a negative size moves the origin), then its two corners: (x, y) and (x + w, y + h).
    double x = rect.x, y = rect.y, w = rect.width, h = rect.height;
    if (w < 0.0) x += w, w = -w;
    if (h < 0.0) y += h, h = -h;
    const double right = x + w, bottom = y + h;
    // Without rotation each corner is FMADD(a, x, y * 0) + tx and FMADD(x, 0, y * d) + ty (asm 0x181ee4c18..0x181ee4c44).
    const double x1 = std::fma(m.a, x, y * 0.0) + m.tx;
    const double y1 = std::fma(x, 0.0, y * m.d) + m.ty;
    const double x2 = std::fma(m.a, right, bottom * 0.0) + m.tx;
    const double y2 = std::fma(right, 0.0, bottom * m.d) + m.ty;
    const double minX = std::min(x1, x2), maxX = std::max(x1, x2);
    const double minY = std::min(y1, y2), maxY = std::max(y1, y2);
    return {minX, minY, maxX - minX, maxY - minY};
}

//@re D SwiftUICore FixedRoundedRect.applying
std::optional<FixedRoundedRect> GlassFlexApplyToRoundedRect(const FixedRoundedRect& path, const GlassFlexMatrix& m) {
    // A matrix with rotation (b or c non-zero, and a or d non-zero) gives nil.
    const bool noRotation = m.c == 0.0 && m.b == 0.0;
    if (!noRotation && (m.a != 0.0 || m.d != 0.0)) return std::nullopt;
    if (!noRotation) throw std::logic_error("GlassFlexApplyToRoundedRect: a quarter turn is not ported");
    if (path.kind == 2) throw std::logic_error("GlassFlexApplyToRoundedRect: FixedRoundedRect kind 2 (four radii) is not read");
    const Rect bounds = GlassFlexApplyToRect({path.x, path.y, path.width, path.height}, m);
    FixedRoundedRect result = path;
    result.x = bounds.x, result.y = bounds.y, result.width = bounds.width, result.height = bounds.height;
    if (path.kind == 0 || path.kind == 1) {
        // The corner size (kind 0: one radius for both sides) through CGSizeApplyAffineTransform, its sign taken from the original
        // (the magnitude of each side); a non-finite corner size is left as it is.
        const bool finite = path.kind == 0 ? Finite(path.cornerWidth) : Finite(path.cornerWidth) && Finite(path.cornerHeight);
        if (!finite) return result;
        const Size size = path.kind == 0 ? Size{path.cornerWidth, path.cornerWidth} : Size{path.cornerWidth, path.cornerHeight};
        const Size applied = ApplyToSize(size, m);
        const double width = std::copysign(std::abs(applied.width), size.width);
        const double height = std::copysign(std::abs(applied.height), size.height);
        // The two sides equal, or within 0.001: one radius (kind 0), or none (kind 3) when it is not positive; else elliptical.
        if (width == height || std::abs(width - height) < 0.001) {
            if (width > 0.0) {
                result.cornerWidth = width, result.cornerHeight = 0.0, result.kind = 0;
            } else {
                result.cornerWidth = 0.0, result.cornerHeight = 0.0, result.kind = 3;
            }
        } else {
            result.cornerWidth = width, result.cornerHeight = height, result.kind = 1;
        }
    }
    return result;
}

} // namespace Glassier::Components
