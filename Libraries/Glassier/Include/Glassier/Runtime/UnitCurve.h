#pragma once

// SwiftUI's UnitCurve.bezier (SwiftUICore 26B131): a cubic from (0, 0) to (1, 1) as a function of its x.
namespace Glassier::Runtime {

struct UnitCurveBezier {
    double startX = 0.0, startY = 0.0, endX = 1.0, endY = 1.0;   // the two control points; their x are held to 0...1

    // The curve's y at x, rounded to 2^-20.
    double ValueAt(double x) const;
    // The curve mirrored on the diagonal, each control point's x and y swapped.
    UnitCurveBezier Inverse() const;
};

} // namespace Glassier::Runtime
