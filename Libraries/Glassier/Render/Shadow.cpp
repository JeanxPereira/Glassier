#include "Render/Shadow.h"

#include "Material/ShadowFit.h"
#include <Glassier/Render/Contents.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Layer.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <string>

namespace Glassier::Render {

namespace F = Material::Filter;

namespace {

//@own: how much of [x, x + 1] a span covers
double Covered(double x, double from, double to) { return std::max(0.0, std::min(x + 1.0, to) - std::max(x, from)); }

// The sharp mask in raster pixels, `left` and `top` the pixel the buffer starts at.
//@own: ScanConverter::render_mask's rule is not read (ShadowMaskCoverage): the area covered, over 16 lines a pixel
void Mask(ShadowRaster& out, const F::Rect& r, double radius, unsigned mask, int left, int top) {
    constexpr int kLines = 16;
    // The corner masks: 1 the minimum x and y, 2 the maximum x, 4 the maximum y, 8 both.
    const auto inset = [&](double y, unsigned topBit, unsigned bottomBit) {
        double d = 0.0;
        if (y < r.y + radius) d = (mask & topBit) != 0 ? r.y + radius - y : 0.0;
        else if (y > r.y + r.h - radius) d = (mask & bottomBit) != 0 ? y - (r.y + r.h - radius) : 0.0;
        return d > 0.0 ? radius - std::sqrt(std::max(0.0, radius * radius - d * d)) : 0.0;
    };
    std::vector<double> row(static_cast<std::size_t>(out.width));
    for (int j = 0; j < out.height; ++j) {
        std::fill(row.begin(), row.end(), 0.0);
        for (int k = 0; k < kLines; ++k) {
            const double y = top + j + (k + 0.5) / kLines;
            if (y < r.y || y >= r.y + r.h) continue;
            const double from = r.x + inset(y, 1, 4), to = r.x + r.w - inset(y, 2, 8);
            for (int i = 0; i < out.width; ++i) row[static_cast<std::size_t>(i)] += Covered(left + i, from, to);
        }
        for (int i = 0; i < out.width; ++i)
            out.alpha[static_cast<std::size_t>(j) * out.width + i] =
                static_cast<std::uint8_t>(std::lround(std::clamp(row[static_cast<std::size_t>(i)] / kLines, 0.0, 1.0) * 255.0));
    }
}

// vImageConvolve_Planar8 along one axis with the divisor 0x4000 and a background of 0 (its rounding: ShadowConvolveRounding).
//@re D QuartzCore __ZN2CA12_GLOBAL__N_117gaussian_vimage_8EPhliiid
void Convolve(std::vector<std::uint8_t>& a, int width, int height, const std::vector<std::int16_t>& k, bool vertical) {
    const int reach = static_cast<int>(k.size()) - 1, n = vertical ? height : width, lines = vertical ? width : height;
    const std::size_t step = vertical ? static_cast<std::size_t>(width) : 1, next = vertical ? 1 : static_cast<std::size_t>(width);
    std::vector<std::uint8_t> line(static_cast<std::size_t>(n));
    for (int l = 0; l < lines; ++l) {
        std::uint8_t* at = a.data() + next * l;
        for (int i = 0; i < n; ++i) line[static_cast<std::size_t>(i)] = at[step * i];
        for (int i = 0; i < n; ++i) {
            int sum = 0;
            for (int q = std::max(-reach, -i); q <= std::min(reach, n - 1 - i); ++q) sum += k[static_cast<std::size_t>(std::abs(q))] * line[static_cast<std::size_t>(i + q)];
            at[step * i] = static_cast<std::uint8_t>(std::min((sum + 0x2000) >> 14, 255));
        }
    }
}

// Ext+256 as render_shadow_path hands it: the NaN 0x7FE00000 is half the shorter side, any other NaN 0.
//@re D QuartzCore __ZN2CA3OGL18render_shadow_pathERNS0_8RendererEPKNS0_5LayerE
double ShadowCorner(const LayerFields& f) {
    const auto radius = static_cast<float>(f.cornerRadius);
    if (!std::isnan(radius)) return radius;
    return std::bit_cast<std::uint32_t>(radius) == 0x7FE00000u ? std::min(f.bounds.w, f.bounds.h) * 0.5 : 0.0;
}

} // namespace

// prepare_layer_image's condition for L flags 0x800 and 0x1000. A layer inside its own opaque shape takes none there; that cull is
// not made here, where the layer's own drawing covers the shadow all the same.
//@re D QuartzCore __ZN2CA3OGL19prepare_layer_imageERNS0_8RendererEPNS0_5LayerERKNS0_6GstateE
bool HasShadow(const LayerFields& f) {
    const float* c = f.shadowColor;
    return f.shadowOpacity != 0 && (c[0] != 0.0f || c[1] != 0.0f || c[2] != 0.0f || c[3] != 0.0f);
}

//@re D QuartzCore __ZN2CA3OGL9LayerNode11compute_dodERNS_6BoundsE
F::Rect ShadowExtent(const LayerFields& f) {
    F::Rect r = f.bounds;
    if (!(std::min(r.w, r.h) > 0.0)) return {};
    const double grow = f.shadowRadius * 2.8;
    r.x -= grow, r.y -= grow, r.w += grow * 2.0, r.h += grow * 2.0;
    r.x += f.shadowOffset[0], r.y += f.shadowOffset[1];
    return r;
}

// k[i] = exp(-0.5 i^2 / sigma^2) * 0.39894 / sigma for i to ceil(2.5 sigma), scaled so the whole sums to 16384, each truncated.
//@re D QuartzCore __ZN2CA12_GLOBAL__N_117gaussian_vimage_8EPhliiid
std::vector<std::int16_t> ShadowKernel(float sigma) {
    const int reach = static_cast<int>(std::ceil(sigma * 2.5f));
    std::vector<double> k(static_cast<std::size_t>(reach) + 1);
    double sum = 0.0;
    for (int i = 0; i <= reach; ++i) {
        k[static_cast<std::size_t>(i)] = std::exp(-0.5 * i * i / (double {sigma} * sigma)) * 0.3989422804014327 / sigma;
        sum += k[static_cast<std::size_t>(i)] * (i == 0 ? 1.0 : 2.0);
    }
    std::vector<std::int16_t> out;
    for (const double v : k) out.push_back(static_cast<std::int16_t>(v * (16384.0 / sum)));
    return out;
}

// The feature get(37) is always there on Metal (0x18dd45d64).
//@re D QuartzCore __ZN2CA3OGL22emit_shadow_round_rectERNS0_7ContextERNS_4RectERKNS_4Vec2IfEEddNS0_13ExtendedColorEibbjjRKNS_9TransformEf
std::optional<ShadowProfile> ShadowProfileOf(const F::Rect& bounds, double radius, unsigned mask, unsigned curve, double sigma) {
    const double outer = sigma * 2.8, reach = outer + radius * (curve != 0 ? 1.528665 : 1.0);
    if ((mask & 0xF) != 15 || (radius < 1.0 && std::min(bounds.w, bounds.h) >= sigma * 5.6) || !(2.0 * reach < bounds.w && 2.0 * reach < bounds.h)) return std::nullopt;
    return ShadowProfile {outer, reach, Material::ShadowUniform(radius, sigma, reach, curve != 0)};
}

// emit_shadow_round_rect's choice of path, then emit_shadow_path's image: the raster at contentsScale halved until its sigma is at
// most 2 (from 4 pixels down), 4 (from 8 down) or 8; padded by ceil(2.8199565 sigma + 0.5), nothing at 0.6 pixels or less, on the left
// and top once and on the right and bottom twice; blurred; drawn over its pixels taken back to the layer's units.
//@re D QuartzCore __ZN2CA3OGL16emit_shadow_pathERNS0_7ContextEdRKNS_4Vec2IfEENS0_13ExtendedColorEibbRKNS_9TransformEPNS_6Render4PathEf
ShadowRaster RasterShadow(const F::Rect& bounds, double radius, unsigned mask, unsigned curve, double sigma, double scale) {
    const double w = bounds.w, h = bounds.h;
    double r = (mask & 0xF) != 0 ? radius : 0.0;
    if (!(std::min(w, h) > 0.0)) return {};
    if (r < 1.0 && std::min(w, h) >= sigma * 5.6)
        throw std::logic_error("NOT VERIFIED: emit_shadow_rect (a shadow of a corner radius under 1), LayerShadow26B131.md");
    const double reach = sigma * 2.8 + r * (curve != 0 ? 1.528665 : 1.0);
    if (2.0 * reach < w && 2.0 * reach < h && (mask & 0xF) == 15)
        throw std::logic_error("RasterShadow: a shape large beside its blur has a profile, not an image");
    r = std::clamp(r, 0.0, std::min(w, h) * 0.5);

    double s = scale, inverse = 1.0 / s, pixels = sigma * s;
    const double limit = pixels > 8.0 ? 8.0 : pixels > 4.0 ? 4.0 : 2.0;
    while (pixels > limit) inverse += inverse, s *= 0.5, pixels *= 0.5;
    ShadowRaster out;
    out.sigma = static_cast<float>(pixels);
    const int pad = out.sigma <= 0.6 ? 0 : static_cast<int>(std::ceil(static_cast<float>(static_cast<double>(out.sigma * 2.8199565f) + 0.5)));
    const F::Rect shape {bounds.x * s, bounds.y * s, w * s, h * s};
    const int left = static_cast<int>(std::floor(shape.x)) - pad, top = static_cast<int>(std::floor(shape.y)) - pad;
    out.width = static_cast<int>(std::ceil(shape.x + shape.w)) - left + 2 * pad;
    out.height = static_cast<int>(std::ceil(shape.y + shape.h)) - top + 2 * pad;
    if (std::int64_t {out.width} * out.height > 0x1000000) throw std::runtime_error("RasterShadow: an image over 0x1000000 bytes");
    out.alpha.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height));
    Mask(out, shape, r * s, mask, left, top);
    if (pad != 0) {
        const std::vector<std::int16_t> kernel = ShadowKernel(out.sigma);
        Convolve(out.alpha, out.width, out.height, kernel, false);
        Convolve(out.alpha, out.width, out.height, kernel, true);
    }
    out.rect = {left * inverse, top * inverse, out.width * inverse, out.height * inverse};
    return out;
}

struct ShadowCache::Entry {
    std::array<double, 7> key {};   // the bounds, the corner radius, the sigma and the scale
    unsigned mask = 0, curve = 0;
    std::unique_ptr<Contents> contents;
    ShadowImage image;
};

//@own: an empty cache over the context its images live in
ShadowCache::ShadowCache(Context& context) : context_(context) {}

//@own: the images go back to the context
ShadowCache::~ShadowCache() = default;

// lookup_rounded_rect_path's key (the rectangle, the radii, the curve) and emit_shadow_path's (the sigma, the scale) in one; a hit
// moves to the front.
//@re D QuartzCore __ZN2CA6Render11ShadowCache24lookup_rounded_rect_pathERKNS_4RectEPNS_4Vec2IdEEb
ShadowImage ShadowCache::Of(const LayerFields& f) {
    const double radius = ShadowCorner(f);
    const std::array<double, 7> key {f.bounds.x, f.bounds.y, f.bounds.w, f.bounds.h, radius, f.shadowRadius, f.contentsScale};
    const unsigned mask = f.maskedCorners & 0xFu, curve = f.cornerCurve & 3u;
    if (auto profile = ShadowProfileOf(f.bounds, radius, mask, curve, f.shadowRadius)) return {nullptr, f.bounds, std::move(profile)};
    const auto at = std::find_if(entries_.begin(), entries_.end(),
                                 [&](const std::unique_ptr<Entry>& e) { return e->key == key && e->mask == mask && e->curve == curve; });
    if (at != entries_.end()) {
        std::rotate(entries_.begin(), at, at + 1);
        return entries_.front()->image;
    }
    const ShadowRaster raster = RasterShadow(f.bounds, radius, mask, curve, f.shadowRadius, f.contentsScale);
    if (raster.alpha.empty()) return {};
    // A8 as the alpha of the contents format: image function 25 reads the alpha alone.
    Image image;
    image.width = raster.width, image.height = raster.height;
    image.rgba.resize(raster.alpha.size() * 4);
    for (std::size_t i = 0; i < raster.alpha.size(); ++i) image.rgba[i * 4 + 3] = static_cast<float>(raster.alpha[i]) / 255.0f;
    auto entry = std::make_unique<Entry>();
    entry->key = key, entry->mask = mask, entry->curve = curve;
    entry->contents = Contents::Create(context_);
    std::string error;
    entry->image = {entry->contents->Set(image, &error), raster.rect};
    if (entry->image.texture == nullptr) throw std::runtime_error("ShadowCache: " + error);
    ++made_;
    entries_.insert(entries_.begin(), std::move(entry));
    return entries_.front()->image;
}

//@own: one bound for the whole cache (Apple's chains hold 8 sigmas and scales a path)
void ShadowCache::Sweep() {
    if (entries_.size() > kCapacity) entries_.resize(kCapacity);
}

//@own: every image given back
void ShadowCache::Clear() { entries_.clear(); }

} // namespace Glassier::Render
