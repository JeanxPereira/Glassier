#include <Glassier/Components/ProgressIndicator.h>
#include <Glassier/Components/SymbolBounce.h>

#include <array>

namespace Glassier::Components {

// bounce_keyframes for the up bounce: three segments of the 0.7 s, each from its scale to the next on its curve.
//@re D RenderBox bounce_keyframes
double SymbolBounceScale(double t) {
    struct Segment {
        double begin, duration, from, to;
        std::array<double, 4> curve;
    };
    static constexpr double kFirst = 0.2167, kSecond = 0.2167;
    static constexpr Segment kSegments[] = {{0.0, kFirst, 1.0, 1.25, {0.55, 0.0, 0.67, 1.0}},
                                           {kFirst, kSecond, 1.25, 0.909, {0.45, 0.0, 0.67, 1.0}},
                                           {kFirst + kSecond, SymbolBounceDuration - kFirst - kSecond, 0.909, 1.0, {0.25, 0.0, 0.55, 1.0}}};
    if (t <= 0.0 || t >= SymbolBounceDuration) return 1.0;
    for (const Segment& s : kSegments)
        if (t < s.begin + s.duration) return s.from + (s.to - s.from) * TimingFunctionAt(s.curve, t - s.begin, s.duration);
    return 1.0;
}

} // namespace Glassier::Components
