#include <Glassier/Material/BlurPyramid.h>

#include <cmath>
#include <cstdint>
#include <limits>

namespace Glassier::Material {

namespace {

constexpr double kDoubleMax = std::numeric_limits<double>::max();
// The origin of CA's infinite rectangle: -DBL_MAX / 2 (0xFFDFFFFFFFFFFFFF, MOV X9 at 0x18de2c114), its size DBL_MAX.
constexpr double kInfiniteOrigin = -kDoubleMax / 2;

struct Pair {
    double x, y;
};

//@own: FCVTZU (float to uint32): truncates toward zero, saturates, NaN is 0
std::uint32_t ToUnsigned(float value) {
    if (!(value > 0.0f)) return 0;
    if (value >= 4294967296.0f) return 0xFFFFFFFFu;
    return static_cast<std::uint32_t>(value);
}

//@own: FCVTZS on a double lane (saturating to int64, NaN 0) followed by XTN (the low 32 bits)
std::int32_t ToInt32Narrow(double value) {
    std::int64_t wide;
    if (std::isnan(value)) {
        wide = 0;
    } else if (value >= 9223372036854775808.0) {
        wide = std::numeric_limits<std::int64_t>::max();
    } else if (value < -9223372036854775808.0) {
        wide = std::numeric_limits<std::int64_t>::min();
    } else {
        wide = static_cast<std::int64_t>(value);
    }
    return static_cast<std::int32_t>(static_cast<std::uint32_t>(static_cast<std::uint64_t>(wide)));
}

//@re D QuartzCore __ZN2CA3OGL32compute_variable_blur_parametersEjjRKNS_6BoundsEfffbb
void ScaleFinite(Pair& origin, Pair& size, double scale) {
    // Each side that is finite: the first component's guard is the size's x, the second's the size's y.
    if (kDoubleMax > size.x) {
        origin.x = scale * origin.x;
        size.x = scale * size.x;
    }
    if (size.y < kDoubleMax) {
        origin.y = scale * origin.y;
        size.y = size.y * scale;
    }
}

} // namespace

//@re D QuartzCore __ZN2CA3OGL32compute_variable_blur_parametersEjjRKNS_6BoundsEfffbb
VariableBlurParameters ComputeVariableBlurParameters(std::uint32_t width, std::uint32_t height, const Bounds& bounds,
                                                     float minRadius, float maxRadius, float scale, bool hasBlurFill,
                                                     bool outset) {
    // The levels: as many as the surface's longest side holds, no more than the largest radius needs (at least two for a
    // radius that is not zero), at most 6 with a blur fill and 7 without.
    const float maxScaled = static_cast<float>(static_cast<double>(maxRadius) * 1.6);
    const std::uint32_t longest = (width > height) ? width : height;
    std::uint32_t levels = ToUnsigned(std::floor(std::log2(static_cast<float>(longest))) + 1.0f);
    std::uint32_t needed = ToUnsigned(std::fmax(std::ceil(std::log2(maxScaled)), 0.0f) + 1.0f);
    if (needed == 1 && maxScaled != 0.0f) needed = 2;
    if (needed < levels) levels = needed;
    const std::uint32_t cap = hasBlurFill ? 6u : 7u;
    const std::uint32_t stable = (levels < cap) ? levels : cap;
    const std::uint32_t stableLevel = ToUnsigned(std::ceil(std::log2(scale)) + static_cast<float>(stable));
    const float stableScale = static_cast<float>(static_cast<std::int32_t>(std::uint32_t{1} << (stableLevel & 31u)));

    // The rectangle: past the largest size the format carries, it is the infinite one.
    const std::int32_t widest = (bounds.w > bounds.h) ? bounds.w : bounds.h;
    const bool infinite = widest > 0x3FFFFFFE;
    Pair origin = infinite ? Pair{kInfiniteOrigin, kInfiniteOrigin} : Pair{static_cast<double>(bounds.x), static_cast<double>(bounds.y)};
    Pair size = infinite ? Pair{kDoubleMax, kDoubleMax} : Pair{static_cast<double>(bounds.w), static_cast<double>(bounds.h)};

    // With `outset`, it grows by 2.8 times the largest radius on each side (an empty result collapses to zero).
    if (outset && std::fmax(size.x, size.y) < kDoubleMax) {
        const double smaller = (size.x < size.y) ? size.x : size.y;
        if (smaller > 0.0) {
            const double negated = static_cast<double>(-maxRadius);
            const double inset = negated * 2.8;
            origin.x += inset;
            origin.y += inset;
            const double grow = negated * -5.6;
            const Pair grown{grow + size.x, grow + size.y};
            const double least = std::fmin(grown.x, grown.y);
            size = (0.0 >= least) ? Pair{0.0, 0.0} : grown;
        }
    }

    // It goes to the grid of the stable level, grows to whole cells of it and comes back.
    const float toGrid = 1.0f / stableScale;
    if (toGrid != 1.0f) ScaleFinite(origin, size, static_cast<double>(toGrid));
    const double longestSide = (size.x > size.y) ? size.x : size.y;
    if (longestSide < kDoubleMax) {
        const double shortest = (size.x < size.y) ? size.x : size.y;
        if (shortest > 0.0) {
            const Pair far{origin.x + size.x, origin.y + size.y};
            origin = {std::floor(origin.x), std::floor(origin.y)};
            size = {std::ceil(far.x) - origin.x, std::ceil(far.y) - origin.y};
        }
    }
    if (stableLevel != 0) ScaleFinite(origin, size, static_cast<double>(stableScale));

    const double largestSide = (size.x > size.y) ? size.x : size.y;
    const bool outOfRange = !(largestSide < 1073741823.0);
    const Pair far{origin.x + size.x, origin.y + size.y};
    const auto halfAway = [](double v) { return ToInt32Narrow(std::copysign(0.5, v) + v); };
    const std::int32_t originX = halfAway(origin.x);
    const std::int32_t originY = halfAway(origin.y);
    const std::int32_t sizeX = static_cast<std::int32_t>(static_cast<std::uint32_t>(halfAway(far.x)) - static_cast<std::uint32_t>(originX));
    const std::int32_t sizeY = static_cast<std::int32_t>(static_cast<std::uint32_t>(halfAway(far.y)) - static_cast<std::uint32_t>(originY));
    // A rectangle off the stable grid is logged by Apple's function as an error and kept as it is.

    // The first level the blur reads: the smallest radius's, below the last level.
    const std::uint32_t lastLevel = (levels != 0) ? levels - 1 : 0;
    const float minScaled = static_cast<float>(static_cast<double>(minRadius) * 1.6);
    std::uint32_t first = ToUnsigned(std::fmax(std::floor(std::log2(minScaled)), 0.0f));
    if (lastLevel < first) first = lastLevel;

    VariableBlurParameters out;
    out.minRadiusScaled = minScaled;
    out.maxRadiusScaled = maxScaled;
    out.firstLevel = first;
    out.levelCount = levels;
    out.stableScale = stableScale;
    out.bounds = outOfRange ? Bounds{-536870911, -536870911, 0x3FFFFFFF, 0x3FFFFFFF} : Bounds{originX, originY, sizeX, sizeY};
    out.rect[0] = origin.x;
    out.rect[1] = origin.y;
    out.rect[2] = size.x;
    out.rect[3] = size.y;
    return out;
}

// At 0x18ded46e0..0x18ded48f4 on 26B131, atom 295 (the same on 26A434 under another number): the least and the largest of the four opacities by the selection the function makes (the pair of the first two,
// then the other two against it), products and widening in floats, FCSEL for each widening.
//@re D QuartzCore __ZN2CA6Render7Updater13prepare_layerERNS1_11GlobalStateERNS1_10LocalStateEPNS0_9LayerNodeERNS1_11LayerShapesERo
void AccumulateGlassBackgroundBlur(BackdropGroupBlur& group, const Filter::KeyValueArray& keys) {
    const double vibrancy = Filter::get_glass_filter_shadow_vibrancy_contribution(keys);
    const double bleedOpacity = keys.get_float_key("inputBleedOpacity", 1.0);
    const bool hasFill = keys.get_float_key("inputBlurFillDarkenOpacity", 0.0) > 0.0 ||
                         keys.get_float_key("inputBlurFillLightenOpacity", 0.0) > 0.0 ||
                         keys.get_float_key("inputBlurFillNormalOpacity", 0.0) > 0.0;
    group.hasBlurFill = group.hasBlurFill || hasFill;

    const double o[4] = {keys.get_float_key("inputBlurOpacity0", 1.0), keys.get_float_key("inputBlurOpacity1", 0.1),
                         keys.get_float_key("inputBlurOpacity2", 0.1), keys.get_float_key("inputBlurOpacity3", 0.4)};
    const bool secondBelowFirst = o[1] < o[0];
    const double* largest = secondBelowFirst ? &o[0] : &o[1];
    const double* smallest = secondBelowFirst ? &o[1] : &o[0];
    const double largestSoFar = *largest;
    if (!(o[3] < o[2])) {
        const double smallerOfPair = secondBelowFirst ? o[1] : o[0];
        if (o[2] < smallerOfPair) smallest = &o[2];
        if (!(o[3] < largestSoFar)) largest = &o[3];
    } else {
        if (o[3] < *smallest) smallest = &o[3];
        if (!(o[2] < largestSoFar)) largest = &o[2];
    }

    const float radius = static_cast<float>(keys.get_float_key("inputBlurRadius", 30.0));
    float lowest = radius * static_cast<float>(*smallest);
    float highest = radius * static_cast<float>(*largest);
    const auto widen = [&](float r) {
        if (lowest > r) lowest = r;
        if (highest < r) highest = r;
    };
    if (vibrancy > 0.0) widen(static_cast<float>(Filter::get_glass_filter_shadow_blur_radius(keys)));
    if (bleedOpacity > 0.0) widen(static_cast<float>(Filter::get_glass_filter_bleed_blur_radius(keys)));
    if (hasFill) widen(static_cast<float>(Filter::get_glass_filter_fill_radius(keys)));

    group.minRadius = (lowest < group.minRadius) ? lowest : group.minRadius;
    group.maxRadius = (group.maxRadius < highest) ? highest : group.maxRadius;
}

// The largest scale of the transform (Context+0x2D8 -> +0x18): with the matrix flag (+0x90 bit 4) the longer of the first
// two columns' lengths, their squares divided by w squared when w is not 1 and kept as squares when both are 1; otherwise the
// uniform factor (+0x80). Then the arguments as GlassDrawSeams.md reads them (0x18e078efc..0x18e079018).
//@re D QuartzCore __ZN2CA3OGL12_GLOBAL__N_119prepare_blur_mipmapERNS0_8RendererEPNS_6Render13BackdropGroupEPKNS4_13BackdropLayerEPNS0_14BackdropBufferE
std::optional<VariableBlurParameters> PrepareBlurMipmap(const BackdropGroupBlur& group, const Filter::Surface& source,
                                                        const Filter::Transform& transform, float captureScale) {
    if (source.width == 0 || source.height == 0) return std::nullopt;
    const float maxRadius = group.maxRadius;
    if (maxRadius == 0.0f) return std::nullopt;
    const float minRadius = group.minRadius;
    const Bounds bounds {source.origin_x, source.origin_y, source.extent_w, source.extent_h};

    double v10, v11;
    if ((transform.flags & Filter::Transform::kMatrix) != 0) {
        const double* m = transform.m;
        double l0 = m[4] * m[4];
        double l1 = m[0] * m[0];
        l0 = std::fma(m[5], m[5], l0);
        l1 = std::fma(m[1], m[1], l1);
        const double w = m[15];
        if (w != 1.0) {
            const double k = 1.0 / (w * w);
            l0 = l0 * k;
            l1 = l1 * k;
        }
        const bool changed = (l1 != 1.0) || (l0 != 1.0);
        v11 = changed ? std::sqrt(l0) : l0;
        v10 = changed ? std::sqrt(l1) : l1;
    } else {
        v10 = transform.scale;
        v11 = v10;
    }
    if (v10 <= v11) v10 = v11;
    const float v19 = static_cast<float>(v10 * static_cast<double>(captureScale));
    return ComputeVariableBlurParameters(static_cast<std::uint32_t>(bounds.w), static_cast<std::uint32_t>(bounds.h), bounds,
                                         minRadius * v19, maxRadius * v19, captureScale, group.hasBlurFill, true);
}

//@re D QuartzCore __ZN2CA3OGL12_GLOBAL__N_119prepare_blur_mipmapERNS0_8RendererEPNS_6Render13BackdropGroupEPKNS4_13BackdropLayerEPNS0_14BackdropBufferE
float PrepareBlurMipmapSourceScale(float sourceScale, bool baseSkipped) {
    return baseSkipped ? sourceScale * 0.5f : sourceScale;
}

} // namespace Glassier::Material
