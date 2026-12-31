// The Spec's numbers evaluated at a point (the shape's dimension): a constant, a line clamped between
// two bounds, a smoothstep between two points with an extent past the second, or a closure. A value
// is 58 bytes (doubles, the kind at +57), a curve 42 bytes (floats, the kind at +41), an angle value
// a value whose sums are taken in SwiftUI Angle's animatable data.
//
// The comparisons follow the branches of the binary, unordered (NaN) cases included: B.LE and B.HI
// are taken when either side is NaN, B.MI and B.GT are not.
#include "RecipeInternal.h"

#include <cmath>

namespace Glassier::Material::Recipe {

namespace {

// The flatness bound of the smoothsteps: MOV X8, #0x3E50000000000000 (2^-26).
constexpr double Flat = 0x1p-26;

//@own: the signed distance the smoothsteps measure, sqrt((x - from)^2) negated when x < from (FCSEL ..., MI)
double SignedDistance(double x, double from) {
    const double distance = std::sqrt((x - from) * (x - from));
    return x < from ? -distance : distance;
}

//@own: the clamp to [0, 1] and the smoothstep polynomial the binary inlines: FCSEL GT 1, then FCSEL GE, then s*s*(3 - 2s)
double SmoothstepWeight(double u) {
    const double upper = u > 1.0 ? 1.0 : u;
    const double s = u >= 0.0 ? upper : 0.0;
    return s * s * (3.0 - (s + s));
}

} // namespace

//@re D DesignLibrary sub_195ED75BC
double ValueSmoothstep(const std::uint8_t* value, double point) {
    const double from = Load<double>(value, 0);
    const double to = Load<double>(value, 8);
    const double a = Load<double>(value, 16);
    const double b = Load<double>(value, 24);
    const double span = std::sqrt((to - from) * (to - from));
    double t = 0.0;
    bool extend = false;
    if (span > Flat) {
        t = SignedDistance(point, from) / span;
        const bool unbounded = Load<std::uint8_t>(value, 56) == 1 || Load<std::uint8_t>(value, 40) == 1;
        extend = !unbounded && t > 1.0;
    }
    if (!extend) {
        double w = 0.0;
        if (span > Flat && t >= 0.0) {
            w = t > 1.0 ? 1.0 : t;
        }
        if (a <= b) {
            return a + (b - a) * w;
        }
        if (!(b <= a)) {
            __builtin_trap();
        }
        return b + (a - b) * (1.0 - w);
    }
    const double end = to + Load<double>(value, 48);
    if (!(to <= end)) {
        __builtin_trap();
    }
    const double c = Load<double>(value, 32);
    const double reach = std::sqrt((end - to) * (end - to));
    const double u = reach > Flat ? SignedDistance(point, to) / reach : 0.0;
    if (!(b < a)) {
        if (!(b <= c)) {
            __builtin_trap();
        }
        return b + (c - b) * SmoothstepWeight(u);
    }
    if (!(c <= a)) {
        __builtin_trap();
    }
    return c + (a - c) * SmoothstepWeight(1.0 - u);
}

//@re D DesignLibrary sub_195ED7BA8
double ValueEvaluate(const std::uint8_t* value, double point) {
    const std::uint8_t kind = Load<std::uint8_t>(value, 57);
    if (kind == 0) {
        return Load<double>(value, 0);
    }
    if (kind == 1) {
        const double magnitude = std::sqrt(point * point);
        const double signedMagnitude = point >= 0.0 ? magnitude : -magnitude;
        double result = signedMagnitude * Load<double>(value, 0) + Load<double>(value, 8);
        const double minimum = Load<double>(value, 16);
        const double raised = !(result < minimum) ? result : minimum;
        if ((Load<std::uint64_t>(value, 24) & 0xFF) != 1) {
            result = raised;
        }
        const double maximum = Load<double>(value, 32);
        if (result > maximum && Load<std::uint8_t>(value, 40) != 1) {
            return maximum;
        }
        return result;
    }
    if (kind == 2) {
        alignas(8) std::uint8_t copy[64] = {};
        std::memcpy(copy, value, 57);
        return ValueSmoothstep(copy, point);
    }
    double out = 0.0;
    const NumberClosure closure = Load<NumberClosure>(value, 0);
    closure(&out, &point, Load<const void*>(value, 8));
    return out;
}

//@re D DesignLibrary sub_195ED7244
float CurveSmoothstep(const std::uint8_t* curve, double point) {
    const double from = Load<double>(curve, 0);
    const double to = Load<double>(curve, 8);
    const float a = Load<float>(curve, 16);
    const float b = Load<float>(curve, 20);
    const double span = std::sqrt((to - from) * (to - from));
    double t = 0.0;
    bool extend = false;
    if (span > Flat) {
        t = SignedDistance(point, from) / span;
        const bool unbounded = Load<std::uint8_t>(curve, 40) == 1 || Load<std::uint8_t>(curve, 28) == 1;
        extend = !unbounded && t > 1.0;
    }
    if (!extend) {
        double w = 0.0;
        if (span > Flat && t >= 0.0) {
            w = t > 1.0 ? 1.0 : t;
        }
        if (a <= b) {
            return a + (b - a) * static_cast<float>(w);
        }
        if (!(b <= a)) {
            __builtin_trap();
        }
        return b + (a - b) * static_cast<float>(1.0 - w);
    }
    const double end = to + Load<double>(curve, 32);
    if (!(to <= end)) {
        __builtin_trap();
    }
    const float c = Load<float>(curve, 24);
    const double reach = std::sqrt((end - to) * (end - to));
    const double u = reach > Flat ? SignedDistance(point, to) / reach : 0.0;
    if (!(b < a)) {
        if (!(b <= c)) {
            __builtin_trap();
        }
        return b + (c - b) * static_cast<float>(SmoothstepWeight(u));
    }
    if (!(c <= a)) {
        __builtin_trap();
    }
    return c + (a - c) * static_cast<float>(SmoothstepWeight(1.0 - u));
}

//@re D DesignLibrary sub_195ED79CC
float CurveEvaluate(const std::uint8_t* curve, double point) {
    const std::uint8_t kind = Load<std::uint8_t>(curve, 41);
    if (kind == 0) {
        return Load<float>(curve, 0);
    }
    if (kind == 1) {
        const double magnitude = std::sqrt(point * point);
        const float signedMagnitude = static_cast<float>(point >= 0.0 ? magnitude : -magnitude);
        const float product = signedMagnitude * Load<float>(curve, 0);
        float result = product + Load<float>(curve, 4);
        const float minimum = Load<float>(curve, 8);
        const float raised = !(result < minimum) ? result : minimum;
        if ((Load<std::uint64_t>(curve, 8) & 0xFF00000000) != 0x100000000) {
            result = raised;
        }
        const float maximum = Load<float>(curve, 16);
        if (result > maximum && (Load<std::uint64_t>(curve, 16) & 0xFF00000000) != 0x100000000) {
            return maximum;
        }
        return result;
    }
    if (kind == 2) {
        alignas(8) std::uint8_t copy[48] = {};
        std::memcpy(copy, curve, 41);
        return CurveSmoothstep(copy, point);
    }
    float out = 0.0f;
    const NumberClosure closure = Load<NumberClosure>(curve, 0);
    closure(&out, &point, Load<const void*>(curve, 8));
    return out;
}

//@re D SwiftUICore _$s7SwiftUI5AngleV14animatableDataSdvg
double AngleAnimatableData(double angle) {
    return angle * 128.0;
}

// The setter stores value * 2^-7 in the Angle; it returns that Angle.
//@re D SwiftUICore _$s7SwiftUI5AngleV14animatableDataSdvs
double AngleWithAnimatableData(double value) {
    return value * 0x1p-7;
}

//@re D SwiftUICore _$s7SwiftUI5AngleV2eeoiySbAC_ACtFZ
bool AngleEqual(double lhs, double rhs) {
    return lhs == rhs;
}

// red, green, blue, opacity: equal when all four are.
//@re D SwiftUICore _$s7SwiftUI5ColorV8ResolvedV2eeoiySbAE_AEtFZ
bool ColorResolvedEqual(const float* lhs, const float* rhs) {
    const bool redGreen = lhs[1] == rhs[1] && lhs[0] == rhs[0];
    const bool rgb = redGreen && lhs[2] == rhs[2];
    return lhs[3] == rhs[3] ? rgb : false;
}

//@re D DesignLibrary sub_195ED7148
double AngleLerp(double t, double from, double to) {
    if (!(to < from)) {
        const double start = AngleAnimatableData(from);
        double angle = AngleWithAnimatableData(AngleAnimatableData(to) - start);
        angle = t * angle;
        const double base = AngleAnimatableData(from);
        return AngleWithAnimatableData(base + AngleAnimatableData(angle));
    }
    if (from < to) {
        __builtin_trap();
    }
    const double rest = 1.0 - t;
    const double start = AngleAnimatableData(to);
    double angle = AngleWithAnimatableData(AngleAnimatableData(from) - start);
    angle = rest * angle;
    const double base = AngleAnimatableData(to);
    return AngleWithAnimatableData(base + AngleAnimatableData(angle));
}

//@re D DesignLibrary sub_195ED7774
double AngleValueSmoothstep(const std::uint8_t* value, double point) {
    const double from = Load<double>(value, 0);
    const double to = Load<double>(value, 8);
    const double a = Load<double>(value, 16);
    const double b = Load<double>(value, 24);
    const double span = std::sqrt((to - from) * (to - from));
    double t = 0.0;
    bool extend = false;
    if (span > Flat) {
        t = SignedDistance(point, from) / span;
        const bool unbounded = Load<std::uint8_t>(value, 56) == 1 || Load<std::uint8_t>(value, 40) == 1;
        extend = !unbounded && t > 1.0;
    }
    if (!extend) {
        double clamped = t >= 0.0 ? t : 0.0;
        clamped = clamped > 1.0 ? 1.0 : clamped;
        return AngleLerp(clamped, a, b);
    }
    const double end = to + Load<double>(value, 48);
    if (!(to <= end)) {
        __builtin_trap();
    }
    const double c = Load<double>(value, 32);
    const double reach = std::sqrt((end - to) * (end - to));
    const double u = reach > Flat ? SignedDistance(point, to) / reach : 0.0;
    if (!(b < a)) {
        if (c < b) {
            __builtin_trap();
        }
        const double w = SmoothstepWeight(u);
        const double start = AngleAnimatableData(b);
        double angle = AngleWithAnimatableData(AngleAnimatableData(c) - start);
        angle = w * angle;
        const double base = AngleAnimatableData(b);
        return AngleWithAnimatableData(base + AngleAnimatableData(angle));
    }
    if (a < c) {
        __builtin_trap();
    }
    const double w = SmoothstepWeight(1.0 - u);
    const double start = AngleAnimatableData(c);
    double angle = AngleWithAnimatableData(AngleAnimatableData(a) - start);
    angle = w * angle;
    const double base = AngleAnimatableData(c);
    return AngleWithAnimatableData(base + AngleAnimatableData(angle));
}

//@re D DesignLibrary sub_195ED7C90
double AngleValueEvaluate(const std::uint8_t* value, double point) {
    const std::uint8_t kind = Load<std::uint8_t>(value, 57);
    if (kind == 0) {
        return Load<double>(value, 0);
    }
    if (kind == 1) {
        const double magnitude = std::sqrt(point * point);
        const double signedMagnitude = point >= 0.0 ? magnitude : -magnitude;
        const double scaled = signedMagnitude * Load<double>(value, 0);
        const double offset = AngleAnimatableData(Load<double>(value, 8));
        double result = AngleWithAnimatableData(offset + AngleAnimatableData(scaled));
        const double minimum = Load<double>(value, 16);
        if ((Load<std::uint64_t>(value, 24) & 0xFF) != 1 && result < minimum) {
            result = minimum;
        }
        const double maximum = Load<double>(value, 32);
        if (result > maximum && Load<std::uint8_t>(value, 40) != 1) {
            return maximum;
        }
        return result;
    }
    if (kind == 2) {
        alignas(8) std::uint8_t copy[64] = {};
        std::memcpy(copy, value, 57);
        return AngleValueSmoothstep(copy, point);
    }
    double out = 0.0;
    const NumberClosure closure = Load<NumberClosure>(value, 0);
    closure(&out, &point, Load<const void*>(value, 8));
    return out;
}

} // namespace Glassier::Material::Recipe
