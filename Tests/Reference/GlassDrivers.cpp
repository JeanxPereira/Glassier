#include "GlassDrivers.h"
#include "Render/Blur.h"
#include <Glassier/Render/Context.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Frame.h>
#include <Glassier/Render/Kernel.h>
#include "Render/SurfaceRules.h"

#include "Material/Blur/GaussianBlur.h"
#include "Material/Filter/ClippedArray.h"
#include "Material/Filter/GlassFilters.h"
#include <Glassier/Material/KeyValueArray.h>
#include "Material/Filter/SdfBounds.h"
#include <Glassier/Material/HighlightGroup.h>
#include "Material/SdfEffect/UberSpec.h"
#include "Material/Tint/TintDraw.h"
#include <Glassier/Runtime/Timing.h>

#include <GlassierKernels.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <deque>
#include <exception>
#include <limits>
#include <list>
#include <map>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace Glassier::Platform {

namespace F = Glassier::Material::Filter;

// ------------------------------------------------------------------------------------------------------------------ Render

namespace {

// The decode tables of the compositing kernels (GlassTexels.glsl): each entry is LoadTexels' float of one channel value, so a
// table read is LoadTexels' division (or binary16's widening) itself. BGRA8Unorm's 256 entries, then RGBA16Unorm's and
// RGBA16Float's 65536 each, every table at an offset a multiple of 256 bytes (a storage buffer's offset alignment).
constexpr std::uint64_t kTableBgra8 = 0, kTableUnorm16 = 1024, kTableHalf = 1024 + 262144, kTableBytes = 1024 + 2 * 262144;

//@own: the bytes of one texel of a surface format
std::uint64_t TexelBytesOf(Render::PixelFormat format) {
    return format == Render::PixelFormat::Bgra8Unorm ? 4 : 8;
}

//@own: the decode table's offset and size for a format, none for one the kernels do not read
std::optional<std::pair<std::uint64_t, std::uint64_t>> TableOf(Render::PixelFormat format) {
    switch (format) {
    case Render::PixelFormat::Bgra8Unorm: return std::pair<std::uint64_t, std::uint64_t> {kTableBgra8, 1024};
    case Render::PixelFormat::Rgba16Unorm: return std::pair<std::uint64_t, std::uint64_t> {kTableUnorm16, 262144};
    case Render::PixelFormat::Rgba16Float: return std::pair<std::uint64_t, std::uint64_t> {kTableHalf, 262144};
    default: return std::nullopt;
    }
}

//@own: the kernels' number of a format (GlassTexels.glsl's kTexel*)
std::uint32_t TexelCodeOf(Render::PixelFormat format) {
    return format == Render::PixelFormat::Bgra8Unorm ? 0u : format == Render::PixelFormat::Rgba16Unorm ? 1u : 2u;
}

struct StoreTexelsArguments {
    std::uint32_t first;
    std::uint32_t count;
    std::uint32_t format;
};

// The registry's constantBytes (Render/Kernels.cpp).
static_assert(sizeof(StoreTexelsArguments) == 12);

// The pixels of one dispatch of GlassStoreTexels.comp: 64 per workgroup, at most 65535 workgroups (the least
// maxComputeWorkGroupCount[0] Vulkan allows).
constexpr std::size_t kStoreTexelsDispatch = std::size_t {64} * 65535;

} // namespace

struct GlassDraw::Impl {
    std::shared_ptr<GpuDevice> gpu;
    std::unique_ptr<Render::Context> context;
    std::string failure;
    Render::Frame* frame = nullptr;   // the call's open frame
    Render::KernelId storeTexels = 0;

    Render::BufferRange tables;   // the decode tables (a Constant range)

    std::vector<std::string> gaussianBlurSeams;   // the last DrawGaussianBlur's

    Render::Frame* Begin();
    bool End();
    bool Failed() const;
    std::optional<Render::BufferRange> StoreTexels(Render::PixelFormat format, std::span<const float> rgba);
};

namespace {

// A call's frame, ended (waited for) by End or, when the call is left early or by an exception, when the scope ends.
class CallFrame {
public:
    //@own: a frame begun for the call
    explicit CallFrame(GlassDraw::Impl& impl) : impl_(impl) { frame_ = impl.Begin(); }
    //@own: the frame ended when the call did not end it
    ~CallFrame() {
        if (frame_ != nullptr) impl_.End();
    }
    CallFrame(const CallFrame&) = delete;
    CallFrame& operator=(const CallFrame&) = delete;
    Render::Frame* operator->() const { return frame_; }
    Render::Frame& operator*() const { return *frame_; }
    explicit operator bool() const { return frame_ != nullptr; }
    //@own: the call's frame ended and waited for: false when the frame failed
    bool End() {
        frame_ = nullptr;
        return impl_.End();
    }

private:
    GlassDraw::Impl& impl_;
    Render::Frame* frame_ = nullptr;
};

} // namespace

//@own: a new frame; draws of the last call cleared
Render::Frame* GlassDraw::Impl::Begin() {
    failure.clear();
    if (frame == nullptr) {
        frame = context->BeginFrame(&failure);
        if (frame == nullptr) return nullptr;
    }
    context->ClearDraws();
    return frame;
}

//@own: the frame ended and waited for; false (and the failure kept) when a call in it failed
bool GlassDraw::Impl::End() {
    frame = nullptr;
    std::string error;
    if (context->EndFrame(Render::FrameEnd::Wait, &error)) return true;
    if (failure.empty()) failure = error;
    return false;
}

//@own: whether a call of the open frame failed (the context's failure)
bool GlassDraw::Impl::Failed() const {
    return !context->Failure().empty();
}

//@own: `rgba` stored as `format`'s texels on the GPU: the floats staged, GlassStoreTexels.comp dispatched to write the texels beside them (StoreTexels' texels, GlassTexels.glsl); the texels' range, none on failure
std::optional<Render::BufferRange> GlassDraw::Impl::StoreTexels(Render::PixelFormat format, std::span<const float> rgba) {
    if (!TableOf(format)) {
        failure = "a surface format the texel kernel does not store";
        return std::nullopt;
    }
    const std::size_t pixels = rgba.size() / 4;
    const std::size_t floatBytes = rgba.size() * sizeof(float);
    const std::optional<Render::BufferRange> floats = frame->Allocate(Render::Arena::Staging, floatBytes, 256);
    const std::optional<Render::BufferRange> texels = frame->Allocate(Render::Arena::Staging, pixels * TexelBytesOf(format), 256);
    if (!floats || !texels) {
        failure = "the buffer pool could not make a buffer";
        return std::nullopt;
    }
    std::memcpy(frame->Bytes(*floats).data(), rgba.data(), floatBytes);
    const Render::BufferRange buffers[2] = {*floats, *texels};
    for (std::size_t first = 0; first < pixels; first += kStoreTexelsDispatch) {
        const std::size_t count = std::min(kStoreTexelsDispatch, pixels - first);
        const StoreTexelsArguments arguments {static_cast<std::uint32_t>(first), static_cast<std::uint32_t>(pixels), TexelCodeOf(format)};
        if (!frame->Dispatch(storeTexels, buffers, std::as_bytes(std::span {&arguments, 1}), static_cast<std::uint32_t>((count + 63) / 64),
                             1)) {
            failure = context->Failure();
            return std::nullopt;
        }
    }
    return *texels;
}

//@own: the object starts empty
GlassDraw::GlassDraw() : impl_(std::make_unique<Impl>()) {}

//@own: the context goes with the object
GlassDraw::~GlassDraw() = default;

//@own: the render context, the compositing kernels' ids and the decode tables (a Constant range: LoadTexels' floats of every channel value)
std::unique_ptr<GlassDraw> GlassDraw::Create(std::shared_ptr<GpuDevice> gpu, std::string* error) {
    std::unique_ptr<GlassDraw> draw(new GlassDraw());
    Impl& impl = *draw->impl_;
    impl.gpu = gpu;
    impl.context = Render::Context::Create(std::move(gpu), error);
    if (!impl.context) return nullptr;
    Render::RegisterKernels();
    impl.storeTexels = *Render::KernelRegistry::Find("GlassStoreTexels");
    std::vector<float> table(65536 * 4);
    std::vector<std::uint8_t> texels(65536 * 8);
    std::vector<float> tables(kTableBytes / sizeof(float));
    // BGRA8Unorm: texel k holds k in every byte; channel 0 (its byte 2) is LoadTexels' float of k.
    for (std::uint32_t k = 0; k < 256; ++k) std::memset(texels.data() + 4 * k, static_cast<int>(k), 4);
    Render::Context::FromTexels(Render::PixelFormat::Bgra8Unorm, std::span(texels.data(), 256 * 4), std::span<float>(table.data(), 256 * 4));
    for (std::uint32_t k = 0; k < 256; ++k) tables[k] = table[4 * k];
    // The 16-bit formats: texel k holds k in every word.
    for (std::uint32_t k = 0; k < 65536; ++k)
        for (std::uint32_t c = 0; c < 4; ++c) {
            const auto word = static_cast<std::uint16_t>(k);
            std::memcpy(texels.data() + 8 * k + 2 * c, &word, 2);
        }
    for (const auto& [format, offset] : {std::pair {Render::PixelFormat::Rgba16Unorm, kTableUnorm16},
                                         std::pair {Render::PixelFormat::Rgba16Float, kTableHalf}}) {
        Render::Context::FromTexels(format, texels, table);
        for (std::uint32_t k = 0; k < 65536; ++k) tables[offset / sizeof(float) + k] = table[4 * k];
    }
    const std::optional<Render::BufferRange> made = impl.context->CreateConstant(std::as_bytes(std::span(tables)), error);
    if (!made) return nullptr;
    impl.tables = *made;
    return draw;
}

//@own: the context
Render::Context& GlassDraw::Context() {
    return *impl_->context;
}

//@own: a surface from the context's recycle list or new (exact size, persistent, its levels under 0x200), pushed with a clear and popped, which clears it
GlassSurface* GlassDraw::CreateSurface(const F::Bounds& bounds, std::uint32_t levels, std::string* error, std::uint32_t flags) {
    Impl& impl = *impl_;
    if (bounds.w <= 0 || bounds.h <= 0 || levels == 0) {
        if (error != nullptr) *error = "an empty surface";
        return nullptr;
    }
    const std::uint32_t asked = flags | Render::kExactSize | Render::kPersistent | (levels > 1 ? Render::kMipLevels : 0u);
    GlassSurface* surface = impl.context->CreateSurface(bounds, asked, {levels}, "GlassDraw", error);
    if (surface == nullptr) return nullptr;
    CallFrame frame(impl);
    if (!frame) {
        if (error != nullptr) *error = impl.failure;
        impl.context->ReleaseSurface(surface);
        return nullptr;
    }
    frame->PushSurface(surface, true, 0);
    frame->PopSurface();
    if (!frame.End()) {
        if (error != nullptr) *error = impl.failure;
        return nullptr;
    }
    return surface;
}

//@own: a one-level surface, a capture's (kCaptureSurfaceFlags), its texels stored from RGBA floats by GlassStoreTexels and copied in whole (no clear: it is not pushed)
GlassSurface* GlassDraw::Upload(int width, int height, std::span<const float> rgba, std::string* error) {
    Impl& impl = *impl_;
    if (rgba.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4) {
        if (error != nullptr) *error = "Upload: the pixels are not width x height RGBA";
        return nullptr;
    }
    const std::uint32_t asked = kCaptureSurfaceFlags | Render::kExactSize | Render::kPersistent;
    GlassSurface* surface = impl.context->CreateSurface({0, 0, width, height}, asked, {1}, "GlassDraw", error);
    if (surface == nullptr) return nullptr;
    CallFrame frame(impl);
    std::optional<Render::BufferRange> texels;
    if (frame) texels = impl.StoreTexels(surface->format, rgba);
    if (!texels || !frame->CopyToSurface(*texels, surface, {0, 0, width, height}) || !frame.End()) {
        if (error != nullptr) *error = impl.failure.empty() ? impl.context->Failure() : impl.failure;
        impl.context->ReleaseSurface(surface);
        return nullptr;
    }
    return surface;
}

// The base path of the pyramid (VariableBlurMipSurface.md, "The passes: the base (fragment) path"), with the arguments
// prepare_blur_mipmap passes on 26B131: a7 = 0 (no white pass), edge mode a8 = 2, a13 = 0, a14 = 0, a15 = 1, a16 = 1,
// a17 = 1 (the levels allocated are the levels filled). The debug byte that keeps the base level (xmmword_1ED92C6A4+3) is
// taken as clear.
//@re D QuartzCore __ZN2CA3OGL7Context32create_variable_blur_mip_surfaceEPNS0_7SurfaceENS_6BoundsENS_4RectEjjfbNS0_15VarBlurEdgeModeEbbbb
GlassSurface* GlassDraw::CreateVariableBlurMipSurface(GlassSurface* a2, const GlassPyramidRequest& request, std::string* error) {
    Impl& impl = *impl_;
    const auto fail = [&]() -> GlassSurface* {
        if (error != nullptr) *error = impl.failure.empty() ? "CreateVariableBlurMipSurface failed" : impl.failure;
        return nullptr;
    };
    const Render::PyramidShape shape = Render::PyramidShapeOf(request);
    if (shape.levels == 0) {
        impl.failure = "a pyramid of no levels";
        return fail();
    }
    const unsigned v18 = shape.levels;
    const F::Bounds v104 = shape.bounds;
    GlassSurface* v28 = CreateSurface(v104, v18, error, kPyramidSurfaceFlags);
    if (v28 == nullptr) return nullptr;
    Render::MarkPyramidSurface(v28, request);

    CallFrame frame(impl);
    if (!frame) return fail();
    Render::DrawPyramidPasses(*frame, a2, v28, request);
    if (!frame.End()) return fail();
    return v28;
}

// The arrangement filter_backdrop makes for the filters is not ported: here the render target is `target`, a6[0] the
// pyramid (bound to unit 0 and read as the field kernels' source), a6[1] none, the scales the pyramid's sample scale and 1, the target's scale 1, the
// gstate an identity transform with the target's rectangle as its clip (init_gstate's flags, blend 1), and the field layer the recipe's shape (its corner
// radius the shape's, its gradient ovalization the shape's) under `placement`.
//@own: the driver of the glass filters on this context
bool GlassDraw::DrawGlass(const Material::Recipe::ResolvedGlass& glass, const GlassPlacement& placement, GlassSurface* pyramid,
                          GlassSurface* target, std::string* error) {
    Impl& impl = *impl_;
    const auto fail = [&]() {
        if (error != nullptr) *error = impl.failure.empty() ? "DrawGlass failed" : impl.failure;
        return false;
    };
    if (pyramid == nullptr || target == nullptr) {
        impl.failure = "DrawGlass needs a pyramid and a target";
        return fail();
    }
    CallFrame frame(impl);
    if (!frame) return fail();
    Render::Frame& c = *frame;
    const Render::Frame::Guard guard(c);
    F::Transform identity;
    identity.m[0] = identity.m[5] = identity.m[10] = identity.m[15] = 1.0;
    F::Gstate base;
    base.transform = &identity;
    base.clip = F::shape_from_rect(target->origin_x, target->origin_y, target->width, target->height);
    // init_gstate's flags for the FilterNode's state: the parent's (none here) masked with 0xFD00, blend 1.
    base.flags = (c.gstate != nullptr ? (c.gstate->flags & 0xFD00u) : 0u) | 1u;
    base.parent = c.set_gstate(&base);
    c.PushSurface(target, true, 0);
    c.array.index_capacity = F::ArrayState::kIndexCapacityAfterFlush;

    F::LayerExtension extension;
    extension.corner_radius = static_cast<float>(glass.Shape.CornerRadius);
    extension.gradient_ovalization = glass.Shape.Ovalization;
    F::Layer field;
    field.transform = placement.transform;
    field.bounds = F::Rect {0.0, 0.0, glass.Shape.Width, glass.Shape.Height};
    field.corner_curve = glass.Shape.CornerCurve;
    field.padding_x = placement.paddingX;
    field.padding_y = placement.paddingY;
    field.extension = &extension;
    F::Layer holder;
    holder.sdf_layer = &field;
    F::Layer layer;
    layer.bounds = field.bounds;
    layer.bounds.apply_transform(placement.transform);
    F::Surface* surfaces[2] = {pyramid, nullptr};
    float scales[2] = {pyramid->sampleScale, 1.0f};

    const F::KeyValueArray background = GlassFilterKeys(glass.GlassBackground);
    const F::Filter backgroundFilter {&background};
    F::GlassBackgroundFilter {}.render(&backgroundFilter, &layer, c, 1.0f, surfaces, scales, &holder, nullptr);
    if (!impl.Failed() && !glass.GlassForeground.empty()) {
        const F::KeyValueArray foreground = GlassFilterKeys(glass.GlassForeground);
        const F::Filter foregroundFilter {&foreground};
        c.ArrayStart();
        F::GlassForegroundFilter {}.render(&foregroundFilter, &layer, c, 1.0f, surfaces, scales, &holder, nullptr);
    }
    c.PopSurface();
    c.set_gstate(base.parent);
    if (!frame.End()) return fail();
    return true;
}

//@own: a whole level read back (the rectangle of the level's size)
bool GlassDraw::ReadBack(const GlassSurface* surface, std::uint32_t level, std::vector<float>& rgba, std::string* error) {
    if (surface == nullptr || level >= surface->levels) {
        if (error != nullptr) *error = "ReadBack: no such level";
        return false;
    }
    const std::int32_t w = std::max(1, surface->width >> level);
    const std::int32_t h = std::max(1, surface->height >> level);
    return ReadBack(surface, level, F::Bounds {0, 0, w, h}, rgba, error);
}

//@own: a rectangle of a level read back by the context
bool GlassDraw::ReadBack(const GlassSurface* surface, std::uint32_t level, const F::Bounds& region, std::vector<float>& rgba,
                         std::string* error) {
    Impl& impl = *impl_;
    if (surface == nullptr) {
        if (error != nullptr) *error = "ReadBack: no such level";
        return false;
    }
    impl.context->ClearDraws();
    return impl.context->ReadBack(surface, level, region, rgba, error);
}

//@own: a rectangle of level 0 stored from RGBA floats by GlassStoreTexels and copied in, as Upload fills a whole surface
bool GlassDraw::UploadRegion(GlassSurface* surface, const F::Bounds& region, std::span<const float> rgba, std::string* error) {
    Impl& impl = *impl_;
    if (surface == nullptr || region.x < 0 || region.y < 0 || region.w < 0 || region.h < 0 ||
        region.x + region.w > surface->width || region.y + region.h > surface->height) {
        if (error != nullptr) *error = "UploadRegion: the rectangle is outside the surface";
        return false;
    }
    if (rgba.size() != static_cast<std::size_t>(region.w) * static_cast<std::size_t>(region.h) * 4) {
        if (error != nullptr) *error = "UploadRegion: the pixels are not the rectangle's RGBA";
        return false;
    }
    if (region.w == 0 || region.h == 0) return true;
    CallFrame frame(impl);
    std::optional<Render::BufferRange> texels;
    if (frame) texels = impl.StoreTexels(surface->format, rgba);
    if (!texels || !frame->CopyToSurface(*texels, surface, region) || !frame.End()) {
        if (error != nullptr) *error = impl.failure.empty() ? impl.context->Failure() : impl.failure;
        return false;
    }
    return true;
}

//@own: Render::Context::AsStored under the name GlassDraw's callers use
void GlassDraw::AsStored(Render::PixelFormat format, std::span<float> rgba) {
    Render::Context::AsStored(format, rgba);
}

//@own: a surface given back to the context: its recycle list keeps it for a later request it matches
void GlassDraw::Release(GlassSurface* surface) {
    if (surface == nullptr) return;
    impl_->context->ReleaseSurface(surface);
}

//@own: the frame at rest, true outside a frame (see GlassDraw.h)
bool GlassDraw::AtRest() const {
    return impl_->frame == nullptr || impl_->frame->AtRest();
}

//@own: the draws the last call recorded
const std::vector<GlassDrawRecord>& GlassDraw::Draws() const {
    return impl_->context->Draws();
}

// The plan of create_blur_surface_internal (Material::Blur::PlanGaussianBlur) drawn as BlurState's methods draw it, and
// upsample_blur_surface's bilinear copy. Read: each pass's texture function and its arguments (downsample_box_4: function 27,
// the four taps and their weights; downsample_box_2: the uber copy at a scale of 2; narrow_blur: function 33..38, the offsets
// times the texel pair, the weights, divide 0; single_pass_blur: function 45, its offsets, the weight 0.25, divide 0; the
// upsample: the copy, function 1). Not read, and Glassier's here: the surfaces PingPongState attaches (one per pass,
// RGBA16Float, BlurSurfaceFormat), the passes' quads (render_pass, BlurPassGeometry), the edges (process_edges and the
// initial copy's padding: the source is copied into a surface 32 pixels larger on each side and transparent there, the pad
// create_blur_surface_internal names for edge mode 0, rounded up to the plan's downsample), the destination's bounds and its
// 1-pixel inset (here the source's bounds), the device's state class and simd path (BlurDeviceCaps: the fragment BlurState),
// and the draw state's texel pair (DrawStateTexel: bind_surface's (1 / width, 1 / height)). NOT VERIFIED beyond the kernels:
// TestGaussianBlur compares the result with Apple's kernels run in this order.
//@own: the driver of the Gaussian blur's passes on this context
GlassSurface* GlassDraw::DrawGaussianBlur(GlassSurface* source, float radius, float scale, std::string* error) {
    Impl& impl = *impl_;
    impl.gaussianBlurSeams.clear();
    std::vector<GlassSurface*> made;
    const auto fail = [&](const std::string& why) -> GlassSurface* {
        for (GlassSurface* surface : made) Release(surface);
        if (error != nullptr) *error = why.empty() ? std::string("DrawGaussianBlur failed") : why;
        return nullptr;
    };
    if (source == nullptr) return fail("DrawGaussianBlur: no source");
    const float sigma = radius * scale;
    const Material::Blur::GaussianBlurPlan plan = Material::Blur::PlanGaussianBlur(sigma, sigma);
    impl.gaussianBlurSeams = plan.seams;
    if (!plan.seams.empty() || plan.steps.empty()) return fail(plan.seams.empty() ? "DrawGaussianBlur: no plan" : plan.seams.front());

    // The surfaces first: CreateSurface ends what a call recorded.
    const int pad = kGaussianBlurPad;
    const auto roundUp = [](int value, int factor) { return (value + factor - 1) / factor * factor; };
    int width = roundUp(source->width + 2 * pad, plan.factorX);
    int height = roundUp(source->height + 2 * pad, plan.factorY);
    std::string why;
    GlassSurface* padded = CreateSurface({0, 0, width, height}, 1, &why, Render::kGaussianBlurSurfaceFlags);
    if (padded == nullptr) return fail(why);
    made.push_back(padded);
    std::vector<GlassSurface*> targets;
    for (const Material::Blur::GaussianBlurStep& step : plan.steps) {
        width /= step.factorX;
        height /= step.factorY;
        GlassSurface* target = CreateSurface({0, 0, width, height}, 1, &why, Render::kGaussianBlurSurfaceFlags);
        if (target == nullptr) return fail(why);
        made.push_back(target);
        targets.push_back(target);
    }
    GlassSurface* destination =
        CreateSurface({source->origin_x, source->origin_y, source->width, source->height}, 1, &why, kCaptureSurfaceFlags);
    if (destination == nullptr) return fail(why);

    CallFrame frame(impl);
    if (!frame) {
        Release(destination);
        return fail(impl.failure);
    }
    Render::Frame& c = *frame;
    GlassSurface* const last = Render::DrawGaussianBlurSteps(c, source, plan, pad, padded, targets);
    const float fx = static_cast<float>(plan.factorX), fy = static_cast<float>(plan.factorY), margin = static_cast<float>(pad);
    Render::DrawBilinearCopy(c, last, destination, margin / fx, margin / fy, (margin + static_cast<float>(destination->width)) / fx,
                             (margin + static_cast<float>(destination->height)) / fy);
    if (!frame.End()) {
        Release(destination);
        return fail(impl.failure);
    }
    for (GlassSurface* surface : made) Release(surface);
    return destination;
}

//@own: the seams of the last Gaussian blur
const std::vector<std::string>& GlassDraw::GaussianBlurSeams() const {
    return impl_->gaussianBlurSeams;
}

} // namespace Glassier::Platform
