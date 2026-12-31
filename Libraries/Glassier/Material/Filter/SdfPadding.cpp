#include <Glassier/Material/SdfPadding.h>

#include <cmath>
#include <cstring>
#include <limits>

// The padding of a filter's field: the table and the arithmetic are the same on 26A434 and on 26B131 (GlassDrawSeams.md,
// 0x18dfdfd70..0x18dfdff58), the gaussian expansion the debug global init_debug sets to 2.8
// (0x40333333, 0x18dd0c0c4..cc).

namespace Glassier::Material::Filter {

namespace {

//@own: a float of the effect run at the layer's own offset
float EffectFloat(const SdfLayer& layer, std::size_t offset) {
    float value;
    std::memcpy(&value, layer.effect + (offset - SdfLayer::kEffectStart), sizeof value);
    return value;
}

//@own: a byte of the effect run at the layer's own offset
std::uint8_t EffectByte(const SdfLayer& layer, std::size_t offset) {
    return layer.effect[offset - SdfLayer::kEffectStart];
}

} // namespace

//@own: a float stored into the effect run, as a configureLayer method stores it
void set_effect_float(SdfLayer& layer, std::size_t offset, float value) {
    std::memcpy(layer.effect + (offset - SdfLayer::kEffectStart), &value, sizeof value);
}

//@own: a byte stored into the effect run
void set_effect_byte(SdfLayer& layer, std::size_t offset, std::uint8_t value) {
    layer.effect[offset - SdfLayer::kEffectStart] = value;
}

//@own: the gradient effect's pointer stored at +0x18
void set_effect_gradient(SdfLayer& layer, const SdfGradient* gradient) {
    std::memcpy(layer.effect, &gradient, sizeof gradient);
}

//@re D QuartzCore __ZNK2CA6Render8SDFLayer11sdf_paddingEv
SdfPadding sdf_padding(const SdfLayer& a) {
    constexpr float kInfinity = std::numeric_limits<float>::infinity();
    // The pair the effect reaches: s8 inside, s9 outside.
    float s8;
    float s9;
    switch (a.effect_type) {
    case SdfLayer::kVisualization:
        s9 = 200.0f;
        s8 = s9;
        break;
    case SdfLayer::kOutput:
        s8 = EffectFloat(a, 0x1C);
        s9 = -EffectFloat(a, 0x18);
        break;
    case SdfLayer::kGradient: {
        s8 = 1.0f;
        s9 = kInfinity;
        const SdfGradient* g;
        std::memcpy(&g, a.effect, sizeof g);
        if (g != nullptr && g->count >= 2 && g->stops != nullptr) {
            const float last = g->stops[g->count - 1];
            s8 = last < 1.0f ? 1.0f : last;
            if (g->edge[3] == 0.0f) {
                const float first = g->stops[0];
                s9 = first > -1.0f ? 1.0f : -first;
            }
        }
        break;
    }
    case SdfLayer::kShadow: {
        s8 = EffectFloat(a, 0x18) * 2.8f;
        s9 = kInfinity;
        if ((EffectByte(a, 0x38) & 1) != 0) {
            const float s0 = std::fabs(EffectFloat(a, 0x1C));
            const float s1 = std::fabs(EffectFloat(a, 0x20));
            s8 = (s0 < s1 ? s1 : s0) + s8;
        }
        break;
    }
    case SdfLayer::kGlassHighlight:
        s9 = EffectFloat(a, 0x18);
        s8 = 1.0f;
        break;
    case SdfLayer::kGlassDisplacement:
        s8 = -EffectFloat(a, 0x24);
        s9 = kInfinity;
        break;
    case SdfLayer::kKeyFillHighlight: {
        s8 = 1.0f;
        // FMAXNM: a NaN gain yields 1.
        const float gain = EffectFloat(a, 0x80);
        const float s1 = std::isnan(gain) ? 1.0f : (gain > 1.0f ? gain : 1.0f);
        const double d1 = static_cast<double>(s1);
        double d0;
        double d2;
        if (EffectByte(a, 0x90) == 1) {
            d0 = d1 * static_cast<double>(EffectFloat(a, 0x2C) + EffectFloat(a, 0x30));
            d2 = static_cast<double>(EffectFloat(a, 0x50) + EffectFloat(a, 0x54));
        } else {
            d0 = d1 * static_cast<double>(EffectFloat(a, 0x60));
            d2 = static_cast<double>(EffectFloat(a, 0x70));
        }
        const double d1b = d1 * d2;
        s9 = static_cast<float>(d0 > d1b ? d0 : d1b);
        break;
    }
    default:   // Fill (2), GradientContour (4)
        s8 = 1.0f;
        s9 = kInfinity;
        break;
    }
    const float s0 = std::fmaf(a.gaussian_radius, 2.8f, a.smoothness);
    const float s2 = s0 + s8;
    const float high = s0 + s9;
    const float offset = a.effect_offset;
    if (offset > 0.0f) return {s2, high + offset};
    return {s2 - offset, high};
}

} // namespace Glassier::Material::Filter
