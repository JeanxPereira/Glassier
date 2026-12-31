#pragma once

// The part drivers of the glass, the reference the tree is compared with, each part drawn alone on Render::Context: GlassDrawContext (Material/Filter) implemented on Render::Frame, the blur pyramid
// QuartzCore's base context draws (Context::create_variable_blur_mip_surface, the fragment path), and a driver that runs the
// glassBackground filter, then the glassForeground filter when the recipe has one, over a pyramid into a target image.
// The kernels, their bindings and samplers, the pipeline spec and the surface formats are Render's (Render/Kernel.h,
// Render/PipelineSpec.h, Render/SurfaceRules.h).

#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Material/BlurPyramid.h>
#include <Glassier/Material/GlassDrawContext.h>
#include <Glassier/Material/KeyValueArray.h>
#include <Glassier/Material/SdfPadding.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/KeyFillHighlight.h>
#include <Glassier/Material/SdfElementGroup.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Pyramid.h>
#include "Render/Blur.h"
#include <Glassier/Render/Context.h>
#include <Glassier/Render/DrawRecord.h>
#include "Render/Blend.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace Glassier::Platform {

// The texture functions the pyramid draws (VariableBlurMipSurface.md): the uber copy, and kernels 39 and 40.
inline constexpr std::uint8_t kTextureFunctionCopy = 1;
inline constexpr std::uint8_t kTextureFunctionVariableBlurDownsample = 39;
inline constexpr std::uint8_t kTextureFunctionVariableBlurClampDownsample = 40;

// The flags QuartzCore creates the glass's surfaces with (create_surface_with_properties' a4): capture_backdrop's capture
// (without the bits its layer, group and debug options add) and create_variable_blur_mip_surface's base (fragment) path.
inline constexpr std::uint32_t kCaptureSurfaceFlags = 0x100040F;
inline constexpr std::uint32_t kPyramidSurfaceFlags = 0x100060F;

// A surface this backend draws into or samples: the render context's (its sampleScale and baseSkipped ride on it until the
// backdrop buffer exists in stage 3).
using GlassSurface = Render::Surface;

// The blur pyramid's request, as prepare_blur_mipmap makes it: the stable-grid bounds and rectangle and the level range of
// ComputeVariableBlurParameters, and the source's scale (the backdrop buffer's +0x1C, the capture's scale) before the pyramid.
using GlassPyramidRequest = Render::PyramidRequest;
inline GlassPyramidRequest GlassPyramidRequestOf(const Material::VariableBlurParameters& parameters, float sourceScale) {
    return Render::PyramidRequestOf(parameters, sourceScale);
}

// Where the recipe's field sits in the target: the field layer's transform and the padding emit_sdf_bounds grows it by
// (Layer+0x68, +0x6C), which the recipe does not give.
struct GlassPlacement {
    Material::Filter::Transform transform;
    float paddingX = 0.0f;
    float paddingY = 0.0f;
};

using Components::GlassFilterKeys;

// What one draw recorded, for a test to read.
using GlassDrawRecord = Render::DrawRecord;

class GlassDraw {
public:
    static std::unique_ptr<GlassDraw> Create(std::shared_ptr<GpuDevice> gpu, std::string* error);
    ~GlassDraw();
    GlassDraw(const GlassDraw&) = delete;
    GlassDraw& operator=(const GlassDraw&) = delete;

    // The render context GlassDraw draws on (decision 10).
    Render::Context& Context();

    // A surface of `levels` levels over `bounds` (origin and size), owned by the context, in SurfacePixelFormat's format for
    // the destination's and `flags`: one of the recycle list the request matches, or a new one, cleared either way.
    GlassSurface* CreateSurface(const Material::Filter::Bounds& bounds, std::uint32_t levels, std::string* error,
                                std::uint32_t flags = 0);
    // A one-level surface holding `rgba` (w x h RGBA floats, row-major), the capture of a backdrop (kCaptureSurfaceFlags),
    // stored as its format holds them (an 8-bit unorm rounds to k / 255 and clamps to [0, 1]). Here and in ReadBack the
    // per-draw memory grows to hold the level when it is larger.
    GlassSurface* Upload(int width, int height, std::span<const float> rgba, std::string* error);
    // CA::OGL::Context::create_variable_blur_mip_surface from `source`, with prepare_blur_mipmap's arguments (a7 0, edge mode
    // 2, a13 0, a14 0, a15 1, a16 1, a17 1). Null on failure.
    GlassSurface* CreateVariableBlurMipSurface(GlassSurface* source, const GlassPyramidRequest& request, std::string* error);
    // GlassBackgroundFilter::render with the recipe's glassBackground inputs, its field the recipe's shape at `placement`,
    // sampling `pyramid`, into `target` (cleared to transparent first); then GlassForegroundFilter::render when the recipe has
    // glassForeground inputs.
    bool DrawGlass(const Material::Recipe::ResolvedGlass& glass, const GlassPlacement& placement, GlassSurface* pyramid,
                   GlassSurface* target, std::string* error);
    // One level of a surface as RGBA floats. The level is copied into a buffer of its own in host-visible memory, host-cached
    // when the device has such a type (a CPU read of uncached memory is slow), invalidated before it is read when that
    // memory is not host-coherent.
    bool ReadBack(const GlassSurface* surface, std::uint32_t level, std::vector<float>& rgba, std::string* error);
    // The rectangle `region` of one level (its origin and size in the level's pixels, inside the level) as RGBA floats, row
    // by row: the copy and the read cover the rectangle alone. An empty rectangle reads nothing.
    bool ReadBack(const GlassSurface* surface, std::uint32_t level, const Material::Filter::Bounds& region,
                  std::vector<float>& rgba, std::string* error);
    // `rgba` (region.w x region.h RGBA floats, row by row) stored into the rectangle `region` of a surface's level 0 as
    // Upload stores its pixels; the rest of the surface is kept.
    bool UploadRegion(GlassSurface* surface, const Material::Filter::Bounds& region, std::span<const float> rgba,
                      std::string* error);
    // RGBA floats made what a surface of `format` stores of them and ReadBack reads back (an 8-bit unorm rounds to k / 255
    // and clamps to [0, 1]), in place.
    static void AsStored(Render::PixelFormat format, std::span<float> rgba);
    // Gives back a surface this object made; the pointer is dead after. Null is ignored. The other surfaces keep their
    // addresses. The surface waits in the context's recycle list (4 collects, 40 for a pyramid) for a later CreateSurface
    // it matches, which clears it as it clears a new one.
    void Release(GlassSurface* surface);

    // The draws of the last CreateVariableBlurMipSurface or DrawGlass.
    const std::vector<GlassDrawRecord>& Draws() const;
    // Whether the context holds no graphics state and no target between two calls, as every call leaves it: whether it
    // returned or a path it reached threw (an unread path throws, naming itself), the context is as the call found it.
    bool AtRest() const;

    // QuartzCore's gaussianBlur filter (SwiftUI's blur(radius:opaque: false): edge mode 0, flags 0x100) of `radius` points over
    // `source` at the surface scale `scale`: the standard deviation is radius x scale pixels (GaussianBlurFilter::render with
    // the transform's scale 1). Material::Blur::PlanGaussianBlur plans the passes; they are drawn as BlurState draws them
    // (downsample_box_4 with downsample_4, downsample_box_2 with the uber copy, one narrow_blur_N per axis or
    // single_pass_blur_3), each into a surface of its own (RGBA16Float), over a copy of the source padded with 32 transparent
    // pixels on each side; then the bilinear copy back (upsample_blur_surface) into a new surface of the source's bounds in
    // the destination's format, which is returned (null on failure or when the plan reaches a path not ported; the plan's
    // seams are in GaussianBlurSeams). The intermediate surfaces are given back before it returns. Draws() holds the passes.
    GlassSurface* DrawGaussianBlur(GlassSurface* source, float radius, float scale, std::string* error);
    // The seams the last DrawGaussianBlur recorded: the plan's, and the drawing's that Glassier chose without a reading.
    const std::vector<std::string>& GaussianBlurSeams() const;
    // The pad the blur's source copy has on each side, in the source's pixels (create_blur_surface_internal's 32 for edge
    // mode 0).
    static constexpr int kGaussianBlurPad = ::Glassier::Render::kGaussianBlurPad;

    struct Impl;   // the context and the compositing state; opaque outside the implementation

private:
    GlassDraw();
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
