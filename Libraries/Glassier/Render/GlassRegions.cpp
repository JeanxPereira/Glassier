// The glass filters' regions (FieldRegion26B131.md, the glass filters' regions; BackdropRegion26B131.md R1): what
// glassBackground and glassForeground draw over, what they read, and what their source sublayer must cover.

#include "Material/Filter/GlassFilters.h"
#include <Glassier/Render/Filter.h>
#include <Glassier/Render/Layer.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Glassier::Render {

namespace {

namespace M = Material::Filter;

constexpr double kMax = std::numeric_limits<double>::max();

//@own: a side that is not positive, the rule FieldRegion26B131.md calls empty
bool Empty(const M::Rect& r) {
    return r.w <= 0.0 || r.h <= 0.0;
}

// outset(R, e): only for a finite rectangle with both sides positive; a result with a side <= 0 keeps its origin and
// takes the size (0, 0).
//@re D QuartzCore __ZNK2CA3OGL21GlassBackgroundFilter3DODEPKNS_6Render6FilterEPKNS2_5LayerERNS_4RectE
M::Rect Outset(M::Rect r, double e) {
    if (std::max(r.w, r.h) < kMax && std::min(r.w, r.h) > 0.0) {
        r.x -= e, r.y -= e, r.w += e + e, r.h += e + e;
        if (r.w <= 0.0 || r.h <= 0.0) r.w = r.h = 0.0;
    }
    return r;
}

// meet: the intersection; an empty one keeps the first rectangle's origin with size (0, 0).
//@re D QuartzCore __ZNK2CA3OGL21GlassBackgroundFilter3DODEPKNS_6Render6FilterEPKNS2_5LayerERNS_4RectE
M::Rect Meet(M::Rect a, const M::Rect& b) {
    if (Empty(a) || Empty(b)) {
        a.w = a.h = 0.0;
        return a;
    }
    const double x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
    const double x1 = std::min(a.x + a.w, b.x + b.w), y1 = std::min(a.y + a.h, b.y + b.h);
    if (x1 <= x0 || y1 <= y0) {
        a.w = a.h = 0.0;
        return a;
    }
    return {x0, y0, x1 - x0, y1 - y0};
}

// union: an empty side takes the other (FMINNM of the origins, FMAXNM of the ends).
//@re D QuartzCore __ZNK2CA3OGL21GlassBackgroundFilter3DODEPKNS_6Render6FilterEPKNS2_5LayerERNS_4RectE
M::Rect Union(const M::Rect& a, const M::Rect& b) {
    if (Empty(b)) return a;
    if (Empty(a)) return b;
    const double x0 = std::fmin(a.x, b.x), y0 = std::fmin(a.y, b.y);
    const double x1 = std::fmax(a.x + a.w, b.x + b.w), y1 = std::fmax(a.y + a.h, b.y + b.h);
    return {x0, y0, x1 - x0, y1 - y0};
}

//@own: a key read as get_float_key does it and narrowed to a float (FCVT S, D in the asm)
float Key(const Filter& f, const char* key, double fallback) {
    return static_cast<float>(f.values.get_float_key(key, fallback));
}

// The ring's reach: rb * 1.4142271248762552 * gef((1 - min(mask, 0)) * ro).
//@re D QuartzCore __ZNK2CA3OGL21GlassBackgroundFilter3DODEPKNS_6Render6FilterEPKNS2_5LayerERNS_4RectE
double RingReach(float mask, float rb, float ro) {
    return static_cast<double>(rb) * 1.4142271248762552 *
           M::gaussian_expansion_factor((1.0 - std::min(static_cast<double>(mask), 0.0)) * static_cast<double>(ro));
}

} // namespace

// backdropRect when its smaller side is above 0, else the layer's bounds with a negative margin taken as 0 under
// sourceSublayerDefinesBounds; then outset by marginWidth when finite and not empty, a side <= 0 giving (0, 0).
//@re D QuartzCore __ZNK2CA6Render13BackdropLayer19get_backdrop_boundsEPKNS0_5LayerERNS_4RectE
M::Rect BackdropBounds(const LayerFields& layer) {
    const BackdropRecord& b = layer.backdrop;
    double m = b.marginWidth;
    M::Rect r;
    if (std::min(b.backdropRect.w, b.backdropRect.h) > 0.0) {
        r = b.backdropRect;
    } else {
        r = layer.bounds;
        if (m < 0.0 && (b.flags & BackdropRecord::kSourceSublayerDefinesBounds) != 0) m = 0.0;
    }
    return Outset(r, m);
}

// DOD(filter, layer, R0): R0 grown by p, met with the layer's bounds; then the shadow, highlight and ring terms, each a
// growth of R0, united in. A backdrop layer whose +12 word has bit 14 (the client's 0x40, inverseMeshed, shifted by 8)
// has an infinite DOD.
//@re D QuartzCore __ZNK2CA3OGL21GlassBackgroundFilter3DODEPKNS_6Render6FilterEPKNS2_5LayerERNS_4RectE
M::Rect GlassBackgroundDod(const Filter& f, const LayerFields& layer, M::Rect r0) {
    const M::KeyValueArray& kv = f.values;
    // 1. the growth p, as floats
    const float bleed = static_cast<float>(M::get_glass_filter_bleed_blur_radius(kv));
    const float blur = Key(f, "inputBlurRadius", 30.0);
    const float fill = static_cast<float>(M::get_glass_filter_fill_radius(kv));
    const float m = std::max({bleed, blur, fill});
    const float m5 = static_cast<float>(static_cast<double>(m) * 5.5999999999999996);
    const float a = std::max(std::fabs(Key(f, "inputInnerRefractionAmount", -150.0)), std::fabs(Key(f, "inputOuterRefractionAmount", 100.0)));
    const float p = std::max(a, m5);
    M::Rect out = Outset(r0, p);
    // 2. the layer's bounds
    if (!Empty(out)) out = Meet(out, layer.bounds);
    // 3. the backdrop clip L
    M::Rect clip = layer.bounds;
    if (layer.subclass == kSubclassBackdrop) {
        if ((layer.backdrop.flags & BackdropRecord::kInverseMeshed) != 0) return {-kMax, -kMax, kMax, kMax};
        clip = (layer.backdrop.flags & (BackdropRecord::kEnabled | BackdropRecord::kTracksLuma)) != 0 ? BackdropBounds(layer) : M::Rect {};
    }
    // 4. the shadow term
    const M::Vec2<double> off = kv.get_vec2_key("inputShadowOffset", {0.0, 10.0});
    const float r = Key(f, "inputShadowRadius", 25.0);
    const float o = Key(f, "inputShadowOpacity", 1.0);
    const float sb = static_cast<float>(M::get_glass_filter_shadow_blur_radius(kv));
    M::Rect s = Outset(r0, M::gaussian_expansion_factor(o) * static_cast<double>(sb + r));
    s.x += static_cast<float>(off.x), s.y += static_cast<float>(off.y);
    if (Key(f, "inputShadowVibrancyContribution", 1.0) > 0.0f && !Empty(s)) s = Meet(s, clip);
    out = Union(out, s);
    // 5. the key/fill highlight term
    const float h = Key(f, "inputKeyFillHighlightEffectOffset", 0.0);
    out = Union(out, Meet(Outset(r0, -h), clip));
    // 6. the ring term
    const float mask = Key(f, "inputRingShadowMask", 1.0);
    const float rb = Key(f, "inputRingShadowBlurRadius", 0.0);
    const float ro = Key(f, "inputRingShadowOpacity", 0.0);
    const float rf = Key(f, "inputRingShadowOffset", 0.0);
    M::Rect q = Outset(r0, RingReach(mask, rb, ro));
    q.y += rf;
    if (mask >= 1.0f && !Empty(q)) q = Meet(q, layer.bounds);
    return Union(out, q);
}

// ROI(filter, R0): R0 united with its growths in the read order, then grown by one and rounded out; the layer is not
// read.
//@re D QuartzCore __ZNK2CA3OGL21GlassBackgroundFilter3ROIEPKNS_6Render6FilterEPKNS2_5LayerERNS_4RectE
M::Rect GlassBackgroundRoi(const Filter& f, M::Rect r0) {
    const M::KeyValueArray& kv = f.values;
    M::Rect out = r0;
    const float o = Key(f, "inputShadowOpacity", 1.0);
    const float r = Key(f, "inputShadowRadius", 25.0);
    const M::Vec2<double> off = kv.get_vec2_key("inputShadowOffset", {0.0, 10.0});
    if (o > 0.0f) {
        const M::Rect s = Outset(r0, static_cast<double>(r) * M::gaussian_expansion_factor(o));
        out = Union(out, s);
        out = Union(out, {s.x - static_cast<float>(off.x), s.y - static_cast<float>(off.y), s.w, s.h});
    }
    const float ro = Key(f, "inputRingShadowOpacity", 0.0);
    if (ro > 0.0f) {
        const float mask = Key(f, "inputRingShadowMask", 1.0);
        const float rb = Key(f, "inputRingShadowBlurRadius", 0.0);
        const float rf = Key(f, "inputRingShadowOffset", 0.0);
        const M::Rect q = Outset(r0, RingReach(mask, rb, ro));
        out = Union(out, q);
        out = Union(out, {q.x, q.y - rf, q.w, q.h});
    }
    const float sb = static_cast<float>(M::get_glass_filter_shadow_blur_radius(kv));
    if (o > 0.0f && Key(f, "inputShadowVibrancyContribution", 1.0) > 0.0f)
        out = Union(out, Outset(r0, std::fabs(Key(f, "inputShadowDistanceOffset", -50.0)) + std::fabs(Key(f, "inputShadowAmount", 200.0)) +
                                        static_cast<double>(sb) * 5.599999904632568));
    out = Union(out, Outset(r0, -Key(f, "inputKeyFillHighlightEffectOffset", 0.0)));
    const float aberration = std::fabs(Key(f, "inputAberrationAmount", 0.0));
    const float blur = Key(f, "inputBlurRadius", 30.0);
    out = Union(out, Outset(r0, aberration + std::fabs(Key(f, "inputInnerRefractionAmount", -150.0)) + static_cast<double>(blur) * 5.599999904632568));
    out = Union(out, Outset(r0, M::get_glass_filter_fill_radius(kv) * 5.599999904632568));
    if (Key(f, "inputRefractionOpacity", 0.0) > 0.0f)
        out = Union(out, Outset(r0, aberration + std::fabs(Key(f, "inputOuterRefractionAmount", 100.0)) + static_cast<double>(blur) * 5.599999904632568));
    if (Key(f, "inputBleedOpacity", 0.0) > 0.0f)
        out = Union(out, Outset(r0, std::fabs(Key(f, "inputBleedAmount", 400.0)) + static_cast<double>(Key(f, "inputBleedBlurRadius", 100.0)) * 5.599999904632568));
    if (std::max(out.w, out.h) < kMax && std::min(out.w, out.h) > 0.0) {
        out = Outset(out, 1.0);
        if (std::max(out.w, out.h) < kMax && std::min(out.w, out.h) > 0.0) {
            const double x0 = std::floor(out.x), y0 = std::floor(out.y);
            out = {x0, y0, std::ceil(out.x + out.w) - x0, std::ceil(out.y + out.h) - y0};
        }
    }
    return out;
}

// DOD and ROI are the same instructions: R outset by max(|refraction|, |aberration|) when finite and not empty.
//@re D QuartzCore __ZNK2CA3OGL21GlassForegroundFilter3DODEPKNS_6Render6FilterEPKNS2_5LayerERNS_4RectE
M::Rect GlassForegroundDod(const Filter& f, M::Rect r) {
    const float p = std::max(std::fabs(Key(f, "inputRefractionAmount", -150.0)), std::fabs(Key(f, "inputAberrationAmount", -15.0)));
    return Outset(r, p);
}

// The source sublayer's ROI: the shadow term always, the ring under its opacity, each in integers united into the
// clip.
//@re D QuartzCore __ZNK2CA3OGL21GlassBackgroundFilter17filter_source_roiERNS0_8RendererEPKNS_6Render6FilterEPKNS0_5LayerERNS_6BoundsE
Bounds GlassBackgroundSourceRoi(const Filter& f, const Bounds& bounds) {
    const M::KeyValueArray& kv = f.values;
    const M::Rect r = std::max(bounds.w, bounds.h) <= 0x3FFFFFFE ? M::Rect {double(bounds.x), double(bounds.y), double(bounds.w), double(bounds.h)}
                                                              : M::Rect {-kMax, -kMax, kMax, kMax};
    const auto integer = [](const M::Rect& t) -> Bounds {
        if (t.w == 0.0 || t.h == 0.0 || std::isnan(t.w) || std::isnan(t.h)) return {};
        const double x0 = std::floor(std::max(t.x, -536870911.0)), y0 = std::floor(std::max(t.y, -536870911.0));
        const double x1 = std::ceil(std::min(t.x + t.w, 536870912.0)), y1 = std::ceil(std::min(t.y + t.h, 536870912.0));
        return {int(x0), int(y0), int(x1 - x0), int(y1 - y0)};
    };
    const auto unite = [](const Bounds& a, const Bounds& b) -> Bounds {
        if (b.w <= 0 || b.h <= 0) return a;
        if (a.w <= 0 || a.h <= 0) return b;
        const int x0 = std::min(a.x, b.x), y0 = std::min(a.y, b.y);
        return {x0, y0, std::max(a.x + a.w, b.x + b.w) - x0, std::max(a.y + a.h, b.y + b.h) - y0};
    };
    Bounds out = bounds;
    const M::Vec2<double> off = kv.get_vec2_key("inputShadowOffset", {0.0, 10.0});
    M::Rect s = Outset(r, static_cast<double>(Key(f, "inputShadowRadius", 25.0)) * M::gaussian_expansion_factor(Key(f, "inputShadowOpacity", 1.0)));
    s.x -= off.x, s.y -= off.y;
    out = unite(out, integer(s));
    const float ro = Key(f, "inputRingShadowOpacity", 0.0);
    if (ro > 0.0f) {
        M::Rect q = Outset(r, RingReach(Key(f, "inputRingShadowMask", 1.0), Key(f, "inputRingShadowBlurRadius", 0.0), ro));
        q.y -= Key(f, "inputRingShadowOffset", 0.0);
        out = unite(out, integer(q));
    }
    return out;
}

} // namespace Glassier::Render
