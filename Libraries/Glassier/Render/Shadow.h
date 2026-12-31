#pragma once

// A layer's shadow of a known shape (shadowPathIsBounds): the A8 image emit_shadow_path makes of the shape and keeps, and the
// rectangle it is drawn over (Glassier-Evidence Notes/QuartzCore/LayerShadow26B131.md). The draw is RenderShadowPath
// (Primitives.h). Read: which path emit_shadow_round_rect takes, the raster's scale, padding and size, the blur's kernel, the
// rectangle, the sampling and the colour. Not read, by name:
//   ShadowMaskCoverage    ScanConverter::render_mask's coverage rule and the path's flattening: the mask is each pixel's covered
//                         area over 16 lines, the corners circular arcs.
//   ShadowConvolveRounding  vImageConvolve_Planar8's rounding: to nearest over the divisor 0x4000.
//   ShadowCompressor      the uniform stretches cut from the image and drawn stretched (emit_n_part_rect): the image is whole.
//   ShadowDither          the draw state's +497 bit 1 with +368 = 1.0 (the context's noise texture): no dither.
//   ShadowContinuousPath  the path of a continuous corner (circular_p and continuous_p): the image has circular arcs of the same radius.
// A shape large beside its blur, all its corners round, has no image: it is drawn by its profile (Path 2).
// Thrown as NOT VERIFIED: emit_shadow_rect (a corner radius under 1, both sides at least 5.6 sigma), and a shadow of the content's silhouette (Graph.cpp).

#include <Glassier/Material/Transform.h>
#include <Glassier/Render/Types.h>

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace Glassier::Render {

class Contents;
class Context;
struct LayerFields;

// Whether a layer asks for a shadow: an opacity and a colour that are not 0.
bool HasShadow(const LayerFields& fields);
// What a layer's shadow covers, in its own space: its bounds outset by 2.8 shadowRadius and moved by the offset.
Material::Filter::Rect ShadowExtent(const LayerFields& fields);

// The blurred mask of a rounded rectangle: coverage bytes, the sigma the blur ran at in pixels, and the rectangle the image is
// drawn over, in the layer's space before the offset.
struct ShadowRaster {
    int width = 0, height = 0;
    std::vector<std::uint8_t> alpha;
    float sigma = 0.0f;
    Material::Filter::Rect rect;
};

// The image of `bounds` with corners of `radius` (those in `mask`), `sigma` the shadowRadius in layer units, `scale` the layer's
// contentsScale. Throws where the path the shape takes is not read.
ShadowRaster RasterShadow(const Material::Filter::Rect& bounds, double radius, unsigned mask, unsigned curve, double sigma, double scale);
// gaussian_vimage_8's kernel: the centre and one side, 14 fractional bits, truncated.
std::vector<std::int16_t> ShadowKernel(float sigma);

// emit_shadow_round_rect's analytic path: how far past the bounds it is drawn (2.8 sigma), how far in from them its corners reach, and the
// numbers of the fragment's fit. None when the shape is not large enough, or has a corner that is not round.
struct ShadowProfile {
    double outer = 0.0, reach = 0.0;
    std::array<float, 7> uniform {};
};
std::optional<ShadowProfile> ShadowProfileOf(const Material::Filter::Rect& bounds, double radius, unsigned mask, unsigned curve, double sigma);

// An image on the GPU and the rectangle it is drawn over; or the profile, and the shape itself as the rectangle.
struct ShadowImage {
    Texture* texture = nullptr;
    Material::Filter::Rect rect;
    std::optional<ShadowProfile> profile = {};
};

// CA::Render::ShadowCache: the images by shape, sigma and scale, kept between frames.
class ShadowCache {
public:
    explicit ShadowCache(Context& context);
    ~ShadowCache();
    ShadowCache(const ShadowCache&) = delete;
    ShadowCache& operator=(const ShadowCache&) = delete;

    // The image of the layer's shadow, made when no kept one matches. Throws as RasterShadow, or when it cannot be uploaded.
    ShadowImage Of(const LayerFields& fields);
    // After a frame: past kCapacity the least recently used images are released.
    void Sweep();
    // Every image released.
    void Clear();
    // How many images were made so far.
    int Made() const { return made_; }
    static constexpr std::size_t kCapacity = 32;

private:
    struct Entry;
    Context& context_;
    std::vector<std::unique_ptr<Entry>> entries_;   // the most recently used first
    int made_ = 0;
};

} // namespace Glassier::Render
