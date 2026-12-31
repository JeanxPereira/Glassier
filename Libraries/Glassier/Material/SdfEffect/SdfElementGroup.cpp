#include <Glassier/Material/SdfElementGroup.h>

#include "Material/Filter/SdfBounds.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace Glassier::Material::SdfEffect {

//@re D SwiftUICore _$s7SwiftUI20GlassEffectContainerV7spacing7contentACyxG12CoreGraphics7CGFloatVSg_xyXEtcfC
double GlassEffectContainerSmoothness(std::optional<double> spacing)
{
    // _GlassEffectContainer.init(smoothness:content:): nil is min(Spacing.defaultValue.width, .height), 8 and 8.
    if (!spacing) return std::min(8.0, 8.0);
    return *spacing;
}

//@re D QuartzCore __ZN2CA3OGL9LayerNode30prepare_sublayers_sdf_blendingEPPNS_5ShapeE
void PrepareSublayersSdfBlending(std::span<SdfElementLayer> elements)
{
    std::vector<Filter::Bounds> region;   // the union *a2, which starts as the empty shape (the tagged word 1)
    for (SdfElementLayer& element : elements) {
        Filter::Bounds v14 = element.bounds;
        if (std::max(v14.w, v14.h) <= 1073741822 && std::min(v14.w, v14.h) >= 1) {
            const std::int32_t v9 = static_cast<std::int32_t>(-element.inner);
            v14.x += v9;
            v14.y += v9;
            v14.w -= 2 * v9;
            v14.h -= 2 * v9;
            if (v14.w < 1 || v14.h <= 0) v14.w = v14.h = 0;
        }
        if (region.empty() && std::min(v14.w, v14.h) >= 1) {
            element.flags40 = (element.flags40 & 0xFFFFFF3Fu) | 0x80u;
        } else {
            bool meets = false;
            for (const Filter::Bounds& r : region)
                if (Filter::shape_intersects(Filter::shape_from_rect(r.x, r.y, r.w, r.h), v14)) meets = true;
            if (!meets) element.flags40 &= 0xFFFFFFBFu;
        }
        if (v14.w > 0 && v14.h > 0) region.push_back(v14);
    }
}

//@re D QuartzCore __ZN2CA3OGL9LayerNode5applyEfPPNS0_7SurfaceEPf
SdfElementDraw SdfElementDrawOf(std::uint32_t flags40, bool subtraction, bool hasOwner, float ownerSmoothness,
                                std::uint64_t ownerFlags, float inner, float outer)
{
    SdfElementDraw draw;
    float v11 = 4096.0f;   // 1166016512
    float smoothness = 0.0f;
    if (hasOwner) {
        smoothness = ownerSmoothness;
        v11 = outer;
        if ((ownerFlags & 0x180000000400ull) != 0) v11 = 4096.0f;
    }
    float v21;
    if (subtraction) {
        draw.blend = 59;
        v21 = v11;
        v11 = inner;
    } else {
        if ((flags40 & 0x80) != 0) {
            draw.blendKept = false;
            draw.blend = 1;
        } else {
            draw.blend = (flags40 & 0x40) != 0 ? 58 : 3;
        }
        v21 = inner;
    }
    draw.smoothness = std::fmax(smoothness, 0.0001f);
    float a6 = 4096.0f;
    if (v21 <= 4096.0f) a6 = v21;
    if (a6 < 1.0f) a6 = 1.0f;
    draw.a5 = v11;
    draw.a6 = a6;
    return draw;
}

//@re D QuartzCore __ZN2CA3OGL7Context17raster_round_rectERKNS_4RectE
Filter::Bounds RasterRoundRect(const Filter::Rect& rect, float bias, bool rotatedOrFlipped)
{
    // qword_18E116C88: 1073741823.0.
    if (std::max(rect.w, rect.h) >= 1073741823.0) return {-536870911, -536870911, 0x3FFFFFFF, 0x3FFFFFFF};
    const std::int32_t x0 = static_cast<std::int32_t>(std::floor(bias + static_cast<float>(rect.x)));
    const std::int32_t x1 = static_cast<std::int32_t>(std::floor(bias + static_cast<float>(rect.x + rect.w)));
    const float b = rotatedOrFlipped ? 1.0f - bias : bias;
    const std::int32_t y0 = static_cast<std::int32_t>(std::floor(b + static_cast<float>(rect.y)));
    const std::int32_t y1 = static_cast<std::int32_t>(std::floor(b + static_cast<float>(rect.y + rect.h)));
    return {x0, y0, x1 - x0, y1 - y0};
}

namespace {

constexpr double kDoubleMax = 1.7976931348623157e308;

// The union compute_dod and add_roi make of two integer bounds: an empty one (a side at or below 0) adds nothing.
//@re D QuartzCore __ZN2CA3OGL11ImagingNode7add_roiERKNS_6BoundsE
Filter::Bounds UniteDodBounds(const Filter::Bounds& a, const Filter::Bounds& b)
{
    const bool aEmpty = a.w <= 0 || a.h <= 0, bEmpty = b.w <= 0 || b.h <= 0;
    if (bEmpty) return a;
    if (aEmpty) return b;
    const std::int32_t x0 = std::min(a.x, b.x), y0 = std::min(a.y, b.y);
    return {x0, y0, std::max(a.x + a.w, b.x + b.w) - x0, std::max(a.y + a.h, b.y + b.h) - y0};
}

}  // namespace

//@re D QuartzCore __ZN2CA3OGL9LayerNode11compute_dodERNS_6BoundsE
Filter::Bounds SdfElementDod(const Filter::Rect& bounds, double scaleX, double scaleY, float inner, bool edgeAntialiasing,
                             float bias)
{
    if (bounds.w == 0.0) return {};   // LABEL_134: v83 (the width) 0 returns the empty domain
    double x = bounds.x, y = bounds.y, w = bounds.w, h = bounds.h;
    // Bit 39 with an owner: outset by the owner's column norms times Layer+104 (a float, widened).
    if (std::max(w, h) < kDoubleMax && std::min(w, h) > 0.0) {
        const double dx = -scaleX * static_cast<double>(inner), dy = -scaleY * static_cast<double>(inner);
        x += dx;
        y += dy;
        w += dx * -2.0;
        h += dy * -2.0;
        if (w <= 0.0 || h <= 0.0) w = h = 0.0;
    }
    // Layer+41 & 0xF: rounded out.
    if (edgeAntialiasing && std::max(w, h) < kDoubleMax && std::min(w, h) > 0.0) {
        const double fx = std::floor(x), fy = std::floor(y);
        w = std::ceil(x + w) - fx;
        h = std::ceil(y + h) - fy;
        x = fx;
        y = fy;
    }
    const Filter::Bounds r = RasterRoundRect({x, y, w, h}, bias, false);
    if (std::max(r.w, r.h) > 1073741822) return r;
    if (r.w == 0 || r.h == 0) return {};
    return UniteDodBounds({}, r);
}

}  // namespace Glassier::Material::SdfEffect
