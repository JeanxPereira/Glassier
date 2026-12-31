#include "Material/Tint/TintDraw.h"

#include <bit>
#include <cmath>
#include <cstring>

namespace Glassier::Material::Tint {

namespace {

//@own: FCVT to binary16 (round to nearest even; a NaN stays quiet with its upper payload), the conversion the binary makes
std::uint16_t ToHalf(float value)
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

//@own: FCVTL, half to float (exact)
float FromHalf(std::uint16_t bits)
{
    const std::uint32_t sign = std::uint32_t(bits & 0x8000u) << 16, e = (bits >> 10) & 0x1Fu, m = bits & 0x3FFu;
    if (e == 0x1F) return std::bit_cast<float>(sign | 0x7F800000u | (m << 13));
    const float magnitude = e ? std::ldexp(float(m | 0x400u), int(e) - 25) : std::ldexp(float(m), -24);
    return sign ? -magnitude : magnitude;
}

//@own: the half comparison FCMP makes (a NaN equals nothing, +0 equals -0)
bool HalfEqual(std::uint16_t a, std::uint16_t b)
{
    const bool nan = ((a & 0x7C00u) == 0x7C00u && (a & 0x3FFu)) || ((b & 0x7C00u) == 0x7C00u && (b & 0x3FFu));
    return !nan && (a == b || ((a | b) & 0x7FFFu) == 0);
}

} // namespace

// 0x18dfc2ee8..0x18dfc2f04: FSUB S0, S10 (last), S9 (first); FDIV S0, #-1.0, S0; STP the offset and first at +0xB0, last
// and the quotient at +0xB8; the colour FCVTL'ed into +256. Without locations first = 0, last = 1.
//@re D QuartzCore __ZN2CA3OGL7SDFNode5applyEfPPNS0_7SurfaceEPf
std::array<float, 60> SdfGradientArguments(float effectOffset, const std::optional<std::vector<float>>& locations,
                                           const std::array<std::uint16_t, 4>& colorHalves)
{
    float first = 0.0f, last = 1.0f;
    if (locations && !locations->empty()) {
        first = locations->front();
        last = locations->back();
    }
    std::array<float, 60> a{};
    a[0] = effectOffset;
    a[1] = first;
    a[2] = last;
    a[3] = -1.0f / (last - first);
    for (std::size_t i = 0; i < 4; ++i) a[20 + i] = FromHalf(colorHalves[i]);
    return a;
}

// The descriptor loop: count ((d >> 3) & 0xF) * (d & 7); a float descriptor aligned to 4 * width, each float stored where
// FCMP S finds it unequal; a half descriptor (bit 7) aligned to 2 * width, FCVT'ed and stored where FCMP H finds it unequal.
//@re D QuartzCore __ZN2CA3OGL12MetalContext28encode_uniform_function_argsERPvPbRKNS1_14FragmentShader4SpecERN1X11DebugStreamE
void EncodeSdfGradientFunctionArgs(const std::array<float, 60>& arguments, std::uint8_t*& destination, bool& changed)
{
    constexpr std::uint8_t descriptors[2] = {0x0c, 0x8c};
    for (unsigned d = 0; d < 2; ++d) {
        const std::uint8_t descriptor = descriptors[d];
        const unsigned width = descriptor & 7, count = ((descriptor >> 3) & 0xF) * width;
        const bool half = (descriptor & 0x80) != 0;
        const std::uintptr_t align = (half ? 2 : 4) * width;
        auto* out = reinterpret_cast<std::uint8_t*>((reinterpret_cast<std::uintptr_t>(destination) + align - 1) / align * align);
        for (unsigned i = 0; i < count; ++i) {
            const float value = arguments[20 * d + i];
            if (half) {
                const std::uint16_t h = ToHalf(value);
                std::uint16_t old;
                std::memcpy(&old, out + 2 * i, 2);
                if (!HalfEqual(old, h)) {
                    std::memcpy(out + 2 * i, &h, 2);
                    changed = true;
                }
            } else {
                float old;
                std::memcpy(&old, out + 4 * i, 4);
                if (old != value) {
                    std::memcpy(out + 4 * i, &value, 4);
                    changed = true;
                }
            }
        }
        destination = out + (half ? 2 : 4) * count;
    }
}

// LABEL_90 serves types 61 and 780 alike; only v16 differs: 2752512 (byte 2 = 42) for 61, 2818048 (43) for 780.
//@re D QuartzCore __ZN2CA3OGL26prepare_compositing_filterERNS0_8RendererERNS0_5LayerEPKNS_6Render6FilterEb
SdfEffect::CompositingVibrantColorMatrix PrepareCompositingBackdropAwareVibrantColorMatrix(
    const SdfEffect::VibrantColorMatrixFilter& filter, float gain, float gamma)
{
    SdfEffect::CompositingVibrantColorMatrix c = SdfEffect::PrepareCompositingVibrantColorMatrix(filter, gain, gamma);
    c.blend = kBackdropAwareVibrantBlend;
    return c;
}

// ~597-612: `v35 = *(float32x4_t *)(v11 + 24)`; the node colour (tail +80) not 0x3C00 x 4 multiplies it (FCVTL, FMUL);
// +16 = 60; Context+176 = v262 (the render layer's +164), +184 (a qword) and +180 zero; +256 the colour.
//@re D QuartzCore __ZN2CA3OGL7SDFNode5applyEfPPNS0_7SurfaceEPf
std::array<float, 60> SdfFillArguments(float effectOffset, const std::array<float, 4>& color,
                                       const std::array<std::uint16_t, 4>& nodeColorHalves)
{
    std::array<float, 60> a{};
    a[0] = effectOffset;
    const bool ones = nodeColorHalves[0] == 0x3C00 && nodeColorHalves[1] == 0x3C00 && nodeColorHalves[2] == 0x3C00 &&
                      nodeColorHalves[3] == 0x3C00;
    for (std::size_t i = 0; i < 4; ++i) a[20 + i] = ones ? color[i] : FromHalf(nodeColorHalves[i]) * color[i];
    return a;
}

// `*(_BYTE *)(*(_QWORD *)(v6 + 728) + 80LL) == 42 && *(_QWORD *)(*(_QWORD *)(v6 + 744) + 8LL) == 0`, then no display or
// has_detached_layers false: `*(_BYTE *)(v5 + 136) = 43`, `*(_BYTE *)(*(_QWORD *)(v6 + 16) + 496LL) = 43`.
//@re D QuartzCore __ZN2CA3OGL11ImagingNode6renderEPNS1_13RenderClosureEj
std::uint8_t ImplicitBackdropBlend(std::uint8_t blend, bool surfaceHasParent, bool detachedLayers)
{
    if (blend == kBackdropAwareVibrantBlend && !surfaceHasParent && !detachedLayers) return 43;
    return blend;
}

// v34/v33 the node's origin and size; v35 the larger side, v36 the smaller; v35 <= 1073741822: origin - 1 and size + 2 (zero
// when either grown side is below 1) taken when v36 >= 1. v90 the clip bounds; not empty: met with the current surface's
// bounds (empty surface or no meeting: size 0); then, not empty, met with the node's (empty node or no meeting: size 0).
//@re D QuartzCore __ZN2CA3OGL11ImagingNode6renderEPNS1_13RenderClosureEj
Filter::Bounds ImplicitBackdropBounds(const Filter::Bounds& node, const Filter::Bounds& clip, const Filter::Bounds& surface)
{
    Filter::Bounds grown = node;
    const int larger = node.w > node.h ? node.w : node.h;
    const int smaller = node.w < node.h ? node.w : node.h;
    if (larger <= 1073741822 && smaller >= 1) {
        grown.x = node.x - 1, grown.y = node.y - 1;
        const bool empty = node.w + 2 < 1 || node.h + 2 < 1;
        grown.w = empty ? 0 : node.w + 2, grown.h = empty ? 0 : node.h + 2;
    }
    const auto meet = [](const Filter::Bounds& a, const Filter::Bounds& b) {
        Filter::Bounds r{0, 0, 0, 0};
        if (b.w <= 0 || b.h <= 0) return r;
        const int x0 = a.x > b.x ? a.x : b.x, y0 = a.y > b.y ? a.y : b.y;
        const int x1 = a.x + a.w < b.x + b.w ? a.x + a.w : b.x + b.w, y1 = a.y + a.h < b.y + b.h ? a.y + a.h : b.y + b.h;
        if (x1 - x0 <= 0 || y1 - y0 <= 0) return r;
        return Filter::Bounds{x0, y0, x1 - x0, y1 - y0};
    };
    Filter::Bounds v90 = clip;
    if (v90.w <= 0 || v90.h <= 0) return Filter::Bounds{0, 0, 0, 0};
    v90 = meet(v90, surface);
    if (v90.w <= 0 || v90.h <= 0) return Filter::Bounds{0, 0, 0, 0};
    return meet(v90, grown);
}

}  // namespace Glassier::Material::Tint
