#include <Glassier/Runtime/UnitCurve.h>

#include <algorithm>
#include <cmath>

namespace Glassier::Runtime {

namespace {

// One coordinate's cubic, ((a * t + b) * t + c) * t.
struct Cubic {
    double a, b, c;
    double At(double t) const { return t * (c + t * (b + a * t)); }
    double Slope(double t) const { return c + t * (b + b + a * 3.0 * t); }
};

//@re D SwiftUICore UnitCurve.CubicSolver.init(startControlPoint:endControlPoint:)
Cubic CubicOf(double start, double end) {
    const double c = start * 3.0, b = (end - start) * 3.0 - c;
    return {1.0 - c - b, b, c};
}

// Eight steps of Newton's from x itself, then a bisection, each until the cubic is within epsilon of x.
//@re D SwiftUICore UnitCurve.CubicSolver.solveX(_:epsilon:)
double SolveX(const Cubic& cubic, double x, double epsilon) {
    double t = x;
    for (int step = 0; step < 8; ++step) {
        const double off = cubic.At(t) - x;
        if (std::fabs(off) < epsilon) return t;
        const double slope = cubic.Slope(t);
        if (std::fabs(slope) < epsilon) break;
        t -= off / slope;
    }
    if (std::fabs(cubic.At(t) - x) < epsilon) return t;
    if (x < 0.0) return 0.0;
    if (x > 1.0) return 1.0;
    double low = 0.0, high = 1.0;
    t = x;
    for (int left = 1024; left > 0; --left) {
        const double at = cubic.At(t);
        if (std::fabs(at - x) < epsilon) break;
        (at - x >= 0.0 ? high : low) = t;
        const bool open = low < high;
        t = low + (high - low) * 0.5;
        if (!open) break;
    }
    return t;
}

} // namespace

//@re D SwiftUICore UnitCurve.value(at:)
double UnitCurveBezier::ValueAt(double x) const {
    const double t = SolveX(CubicOf(std::clamp(startX, 0.0, 1.0), std::clamp(endX, 0.0, 1.0)), x, 0x1p-20);
    return std::round(CubicOf(startY, endY).At(t) * 1048576.0) * 0x1p-20;
}

//@re D SwiftUICore UnitCurve.inverse.getter
UnitCurveBezier UnitCurveBezier::Inverse() const {
    return {startY, startX, endY, endX};
}

} // namespace Glassier::Runtime
