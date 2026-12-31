#include <Glassier/Material/ColorMap.h>

#include <bit>
#include <cmath>
#include <cstddef>
#include <stdexcept>

namespace Glassier::Material::Tint {

namespace {

//@own: FCVT / FCVTN to binary16 (round to nearest even; a NaN stays quiet with its upper payload), the conversion the binary makes
std::uint16_t HalfOf(float value)
{
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    const std::uint32_t sign = (bits >> 16) & 0x8000u, magnitude = bits & 0x7FFFFFFFu;
    if (magnitude > 0x7F800000u) return std::uint16_t(sign | 0x7E00u | ((magnitude >> 13) & 0x3FFu));
    if (magnitude >= 0x477FF000u) return std::uint16_t(sign | 0x7C00u);  // rounds to 65520 or past: infinity
    const int exponent = int(magnitude >> 23);
    const std::uint32_t mantissa = (magnitude & 0x7FFFFFu) | (exponent ? 0x800000u : 0u);
    const int shift = exponent < 113 ? 126 - exponent : 13;  // 113: the float exponent of 2^-14
    if (shift > 24) return std::uint16_t(sign);
    std::uint32_t q = mantissa >> shift;
    const std::uint32_t rest = mantissa & ((1u << shift) - 1u), half = 1u << (shift - 1);
    if (rest > half || (rest == half && (q & 1u))) ++q;
    if (exponent >= 113) q += std::uint32_t(exponent - 113) << 10;  // a rounding carry moves into the exponent
    return std::uint16_t(sign | q);
}

} // namespace

// D4 = 3 x1 (cx), D5 = 3 (x2 - x1) - cx (bx), D6 = 1 - 3 (x2 - x1) (ax); the error (ax s + bx) s + cx) s - x and the
// slope (3 ax s + 2 bx) s + cx as FMADD / FNMSUB chains; eight Newton steps; then, for x in [0, 1], bisection on [0, 1]
// from s = x for at most 1024 steps while lo < hi (qword_18E116978 = 1e-6 the slope floor). The y the same way: by and ay
// from y1, y2, the last product unfused.
//@re D QuartzCore __ZN2CA6Render14TimingFunction8evaluateEPKddd
double EvaluateTimingFunction(const std::array<double, 4>& p, double x, double epsilon)
{
    const double cx = p[0] * 3.0;
    const double dx3 = (p[2] - p[0]) * 3.0;
    const double bx = dx3 - cx;
    const double ax = 1.0 - dx3;
    const double ax3 = ax * 3.0, bx2 = bx + bx;
    const auto error = [&](double s) { return std::fma(std::fma(std::fma(s, ax, bx), s, cx), s, -x); };
    double s = x;
    bool solved = false;
    for (int steps = 8; steps != 0; --steps) {
        const double e = error(s);
        if (std::fabs(e) < epsilon) {
            solved = true;
            break;
        }
        const double slope = std::fma(std::fma(ax3, s, bx2), s, cx);
        if (std::fabs(slope) < 9.9999999999999995e-07) break;
        s = s - e / slope;
    }
    if (!solved) {
        if (x < 0.0) {
            s = 0.0;
        } else if (x > 1.0) {
            s = 1.0;
        } else {
            double hi = 1.0, lo = 0.0;
            s = x;
            for (int w = -1023;; ++w) {
                const double e = error(s);
                if (std::fabs(e) < epsilon) break;
                const bool below = e < 0.0;
                lo = below ? s : lo;
                hi = below ? hi : s;
                s = std::fma(hi - lo, 0.5, lo);
                if (!(lo < hi) || w == 0) break;
            }
        }
    }
    const double dy3 = (p[3] - p[1]) * 3.0;
    const double ay = 1.0 - dy3;
    const double cy = p[1] * 3.0;
    const double by = dy3 - cy;
    return std::fma(std::fma(s, ay, by), s, cy) * s;
}

// The loop of 0x18dfa9268..0x18dfa94f0: S10 the texel's position, S11 the location ahead, S14 the one behind, S15 the
// segment's 1 / length, X20 / X23 the stops behind and ahead, X22 the segment's timing function; a texel past the last
// stop makes both locations 2.0 (no segment). The mixes are the binary's FMADD / FNMSUB / FMLA, fused as there.
//@re D QuartzCore __ZNK2CA6Render8Gradient16create_color_mapEP12CGColorSpaceb
std::optional<ColorMap> CreateColorMap(const Gradient& gradient)
{
    const std::size_t count = gradient.stops.size();
    if (count < 2) return std::nullopt;
    const bool hasLocations = gradient.locations.has_value(), hasCurves = gradient.interpolations.has_value();
    if ((hasLocations && gradient.locations->size() < count) || (hasCurves && gradient.interpolations->size() < count - 1))
        throw std::invalid_argument("CreateColorMap: fewer locations or interpolations than the stops ask");
    const bool premultiplied = (gradient.flags & kGradientPremultiplied) != 0;
    float step = 1.0f / 256.0f;
    float x = step * 0.5f;
    float ahead = 0.0f;
    if (hasLocations) {
        ahead = (*gradient.locations)[0];
        if ((gradient.flags & kGradientSpansLocations) != 0) {
            step = ((*gradient.locations)[count - 1] - ahead) / 256.0f;
            x = float(std::fma(double(step), 0.5, double(ahead)));
        }
    }
    if ((std::bit_cast<std::uint32_t>(step) & 0x7FFFFFFFu) > 0x7F7FFFFFu) return std::nullopt;

    const float uniformStep = 1.0f / float(count - 1);
    float inverse = 1.0f / (ahead - ahead);
    float behind = ahead;
    std::size_t k = 0, before = 0, after = 0, curve = 0, curveAhead = 0;
    float headroom = 1.0f;
    ColorMap map;
    for (std::size_t i = 0; i < 256; ++i) {
        if (!(x < ahead)) {
            float next;
            do {
                before = after;
                ++k;
                next = 2.0f;
                std::size_t curveNext;
                if (count <= k) {
                    ahead = 2.0f;
                    curveNext = curveAhead;
                } else {
                    next = hasLocations ? (*gradient.locations)[k] : ahead + uniformStep;
                    inverse = 1.0f / (next - ahead);
                    after = before + 1;
                    curveNext = curveAhead + (hasCurves ? 1 : 0);
                }
                curve = curveAhead;
                behind = ahead;
                curveAhead = curveNext;
                ahead = next;
            } while (!(x < next));
        }
        const GradientStop& c0 = gradient.stops[before];
        const GradientStop& c1 = gradient.stops[after];
        float r, g, b, a, h;
        const bool mixes = ahead > behind;
        if (mixes) {
            float t = inverse * (x - behind);
            if (hasCurves) t = float(EvaluateTimingFunction((*gradient.interpolations)[curve], double(t), 1.0000000000000001e-05));
            float alphaFrom, alphaSpan;
            if (!premultiplied) {
                r = std::fma(c1.red - c0.red, t, c0.red);
                g = std::fma(c1.green - c0.green, t, c0.green);
                b = std::fma(c1.blue - c0.blue, t, c0.blue);
                alphaFrom = c0.alpha;
                alphaSpan = c1.alpha - c0.alpha;
            } else {
                alphaFrom = c0.alpha;
                const float r0 = c0.alpha * c0.red;
                r = std::fma(std::fma(c1.alpha, c1.red, -r0), t, r0);
                const float g0 = c0.green * c0.alpha, b0 = c0.blue * c0.alpha;
                g = std::fma(std::fma(c1.green, c1.alpha, -g0), t, g0);
                b = std::fma(std::fma(c1.blue, c1.alpha, -b0), t, b0);
                alphaSpan = c1.alpha - c0.alpha;
            }
            a = std::fma(alphaSpan, t, alphaFrom);
            h = c0.headroom > c1.headroom ? c0.headroom : c1.headroom;
        } else {
            r = c0.red;
            g = c0.green;
            b = c0.blue;
            a = c0.alpha;
            h = c0.headroom;
        }
        if (!mixes || !premultiplied) {
            r = a * r;
            g = g * a;
            b = b * a;
        }
        map.texels[4 * i + 0] = HalfOf(r);
        map.texels[4 * i + 1] = HalfOf(g);
        map.texels[4 * i + 2] = HalfOf(b);
        map.texels[4 * i + 3] = HalfOf(a);
        headroom = h > headroom ? h : headroom;
        x = x + step;
    }
    map.headroom = headroom;
    return map;
}

//@re D QuartzCore -[CASDFGradientEffect configureLayer:transaction:]
Gradient SdfGradientOf(const std::vector<GradientStop>& colors, const std::optional<std::vector<float>>& distances,
                       const std::optional<std::vector<std::array<double, 4>>>& interpolations, bool premultiplied)
{
    std::uint32_t constructorFlags = distances ? 34u : 32u;
    if (interpolations) constructorFlags |= 4u;
    if (premultiplied) constructorFlags |= 0x10u;
    Gradient g;
    g.flags = (constructorFlags << 8) | 0x13u;
    g.stops = colors;
    if (distances) {
        // set_locations copies min(count, array) floats and fills the rest with a pattern (unk_18E1189B0) not read here.
        if (distances->size() != colors.size())
            throw std::invalid_argument("SdfGradientOf: a distance a stop (set_locations' fill pattern is not read)");
        bool rising = true;
        for (std::size_t i = 1; i < distances->size(); ++i)
            if ((*distances)[i] < (*distances)[i - 1]) rising = false;
        g.flags = (g.flags & 0xFFFFFCFFu) | (rising ? 0x100u : 0u) | 0x200u;
        g.locations = distances;
    }
    if (interpolations) {
        const std::size_t segments = colors.empty() ? 0 : colors.size() - 1;
        std::vector<std::array<double, 4>> curves(segments, std::array<double, 4>{0.0, 0.0, 1.0, 1.0});
        for (std::size_t i = 0; i < segments && i < interpolations->size(); ++i) curves[i] = (*interpolations)[i];
        g.interpolations = curves;
    }
    return g;
}

}  // namespace Glassier::Material::Tint
