#include <Glassier/Window/WindowRenderer.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/GpuSurface.h>

#include <cmath>

#include "Material/ImageOps.h"
#include "Material/SrgbPowExceptions.h"
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>
#include <Glassier/Render/Kernel.h>

#include <bit>
#include "Render/Renderer.h"
#include "Render/Swap.h"
#include "Render/Update.h"

#include <array>
#include <algorithm>
#include <cstring>
#include <optional>
#include <span>
#include <vector>

namespace Glassier::Platform {

namespace {

// The pixels drawn again for nothing that cost less than another rectangle of the damage: every layer it meets is recorded once more for it.
// Measured with the pointer along the Dock (DockCheck --sweep).
constexpr std::int64_t kWaste = 4096;

// DestinationHalves' push constants (DestinationHalves.comp).
struct Arguments {
    std::int32_t originX = 0, originY = 0, layerWidth = 0, layerHeight = 0, windowX = 0, windowY = 0, windowWidth = 0, windowHeight = 0;
    std::int32_t partX = 0, partY = 0, partWidth = 0, partHeight = 0, capLeft = 0, capTop = 0, capRight = 0, capBottom = 0;
    std::uint32_t count = 0, width = 0;
    std::int32_t cap = 0, side = 0;
    std::uint32_t shadowed = 0;
    std::int32_t borderAt = -1;          // the first float of the state's rim coverage in the mask range, -1 for none
    std::uint32_t borderColor[4] = {};   // the rim's premultiplied colour, the floats' bits
};
static_assert(sizeof(Arguments) == 104);   // the registry's constantBytes for DestinationHalves (Render/Kernels.cpp)

} // namespace

struct WindowRenderer::Impl {
    std::shared_ptr<GpuDevice> gpu;
    std::unique_ptr<Render::Context> context;
    Render::LayerContext layers;
    std::unique_ptr<Render::Renderer> renderer;
    Render::Surface* destination = nullptr;
    Render::Bounds bounds;
    double scale = 1.0;
    Render::Swap swap {1};
    bool isNew = false;
    Render::KernelId kernel {}, texelsKernel {}, overKernel {};
    Render::Texture* under = nullptr;
    bool linear = false;   // the compositor blends in linear light
    Render::Region underChanged;   // in pixels, until the next frame
    Render::BufferRange exceptions {};
    Render::BufferRange opaque {};      // the halves of an opaque texel's bytes
    std::vector<float> coverage;       // the corner mask's channel 3, side * side
    struct Border {
        std::vector<float> coverage;     // CornerBorderImage's channel 3, side * side; empty for none
        float color[4] = {};             // premultiplied
    };
    std::array<Border, 2> borders;       // by the window's state
    int activeState = 1;
    int cap = 0, side = 0;
    bool maskDirty = false;
    std::optional<Render::BufferRange> mask;
    struct Shadow {
        std::optional<Render::BufferRange> layer;   // at its smallest: each edge and the centre one pixel thick
        int capLeft = 0, capTop = 0, capRight = 0, capBottom = 0;
        ShadowMargins margins;
    };
    std::array<Shadow, 2> shadows;   // by the window's state, 1 the active one
};

//@own: private constructor
WindowRenderer::WindowRenderer() : impl_(std::make_unique<Impl>()) {}

//@own: the destination and the renderer given back to the context before it is destroyed
WindowRenderer::~WindowRenderer() {
    Impl& impl = *impl_;
    if (impl.context && impl.destination != nullptr) impl.context->ReleaseSurface(impl.destination);
    impl.renderer.reset();
}

//@own: the window's renderer: a Render::Context, a Renderer over it and the hand-off's kernel and powf exceptions
std::unique_ptr<WindowRenderer> WindowRenderer::Create(std::shared_ptr<GpuDevice> gpu, std::string* error) {
    if (!gpu) {
        if (error != nullptr) *error = "WindowRenderer: no device";
        return nullptr;
    }
    std::unique_ptr<WindowRenderer> window(new WindowRenderer());
    Impl& impl = *window->impl_;
    impl.gpu = gpu;
    impl.context = Render::Context::Create(std::move(gpu), error);
    if (!impl.context) return nullptr;
    Render::RegisterKernels();
    impl.kernel = *Render::KernelRegistry::Find("DestinationHalves");
    impl.texelsKernel = *Render::KernelRegistry::Find("WindowTexels");
    impl.overKernel = *Render::KernelRegistry::Find("OverHalves");
    const std::span<const std::uint32_t> table = Material::SrgbPowExceptions();
    const std::optional<Render::BufferRange> exceptions = impl.context->CreateConstant(std::as_bytes(table), error);
    if (!exceptions) return nullptr;
    impl.exceptions = *exceptions;
    // Byte k of an opaque texel, converted as every pixel is on the CPU.
    Image bytes = Image::Make(256, 1);
    for (int k = 0; k < 256; ++k) {
        float* p = bytes.Pixel(k, 0);
        p[0] = p[1] = p[2] = static_cast<float>(k) / 255.0f, p[3] = 1.0f;
    }
    std::array<std::uint16_t, 4 * 256> converted {};
    ToHalfFloatLinearPremultiplied(bytes, converted.data());
    std::array<std::uint16_t, 256> halves {};
    for (std::size_t k = 0; k < 256; ++k) halves[k] = converted[4 * k];
    const std::optional<Render::BufferRange> opaque = impl.context->CreateConstant(std::as_bytes(std::span<const std::uint16_t>(halves)), error);
    if (!opaque) return nullptr;
    impl.opaque = *opaque;
    impl.renderer = Render::Renderer::Create(*impl.context);
    impl.renderer->SetClearsUncovered(true);
    return window;
}

//@own: accessors
Render::Context& WindowRenderer::Context() { return *impl_->context; }

//@own: accessors
const std::shared_ptr<GpuDevice>& WindowRenderer::Gpu() const { return impl_->gpu; }

//@own: accessors
Render::LayerContext& WindowRenderer::Layers() { return impl_->layers; }

//@own: accessors
Render::Surface* WindowRenderer::Destination() const { return impl_->destination; }

//@own: the context's counters
const Render::Statistics& WindowRenderer::Stats() const { return impl_->context->Stats(); }

//@own: a new destination of the size, persistent and exact, the whole of it damage at the next frame
bool WindowRenderer::Resize(int widthPx, int heightPx, std::string* error) {
    Impl& impl = *impl_;
    Render::SurfaceProperties properties;
    properties.format = Render::PixelFormat::Bgra8Unorm;
    const Render::Bounds bounds {0, 0, widthPx, heightPx};
    Render::Surface* made = impl.context->CreateSurface(bounds, Render::kExactSize | Render::kPersistent | 0xF, properties, "destination", error);
    if (made == nullptr) return false;
    if (impl.destination != nullptr) impl.context->ReleaseSurface(impl.destination);
    impl.destination = made;
    impl.bounds = bounds;
    impl.renderer->SetDestination(made);
    impl.isNew = true;
    return true;
}

// The surface's scale handed to CAViewUpdate2 under 0x800 (Notes/AppKit/LocallyRenderedLayerSurface26B131.md), which view_draw gives
// Renderer::set_device_scale when it changed (0x18de7d228); a changed surface is marked and drawn whole.
//@re D AppKit ___NSCGSWindowLocallyRenderedLayerSurfaceMark__block_invoke
void WindowRenderer::SetDeviceScale(double scale) {
    Impl& impl = *impl_;
    if (scale == impl.scale) return;
    impl.renderer->SetDeviceScale(scale);
    impl.scale = scale;
    impl.isNew = true;
}

//@own: accessors
double WindowRenderer::DeviceScale() const { return impl_->scale; }

//@own: what is under the window, and where it changed kept until the next frame
void WindowRenderer::SetUnder(Render::Texture* under, std::span<const Render::Bounds> changed, bool linear) {
    Impl& impl = *impl_;
    if (under != impl.under || linear != impl.linear) impl.renderer->SetUnder(under), impl.isNew = true;
    impl.under = under, impl.linear = linear;
    for (const Render::Bounds& b : changed) impl.underChanged.Unite(b);
}

//@own: the corner mask's coverage kept until the hand-off needs it on the GPU
void WindowRenderer::SetCorner(const Image* mask, int capPx) {
    Impl& impl = *impl_;
    impl.coverage.clear();
    impl.cap = impl.side = 0;
    if (mask != nullptr) {
        impl.side = mask->width;
        impl.cap = capPx;
        impl.coverage.resize(static_cast<std::size_t>(mask->width) * static_cast<std::size_t>(mask->height));
        for (std::size_t i = 0; i < impl.coverage.size(); ++i) impl.coverage[i] = mask->rgba[4 * i + 3];
    }
    impl.maskDirty = true;
}

//@own: a state's inner rim kept until the hand-off needs it on the GPU, beside the corner's coverage
void WindowRenderer::SetBorder(int state, const Image* coverage, double alpha, bool white) {
    Impl::Border& border = impl_->borders[static_cast<std::size_t>(state)];
    border = {};
    if (coverage != nullptr) {
        border.coverage.resize(static_cast<std::size_t>(coverage->width) * static_cast<std::size_t>(coverage->height));
        for (std::size_t i = 0; i < border.coverage.size(); ++i) border.coverage[i] = coverage->rgba[4 * i + 3];
        const float channel = white ? static_cast<float>(alpha) : 0.0f;
        border.color[0] = border.color[1] = border.color[2] = channel;
        border.color[3] = static_cast<float>(alpha);
    }
    impl_->maskDirty = true;
}

//@own: accessors
void WindowRenderer::SetActiveState(int state) { impl_->activeState = state; }

// view_draw's frame around Renderer::render: the tree committed, the update built at the host's time (RU: update+64) and the
// layers added, a new destination's damage made whole (CAViewUpdate2's view_invalidate of the whole view), the swap's pending
// damage united into the update's, the layers drawn inside it. An empty damage draws nothing (the renderer is called only
// when the damage is not empty or the update has backdrop records, and with backdrop records and no damage it draws nothing).
//@re D QuartzCore view_draw
bool WindowRenderer::Draw(double timeSeconds, Drawn* drawn, std::string* error) {
    Impl& impl = *impl_;
    if (impl.destination == nullptr) {
        if (error != nullptr) *error = "WindowRenderer::Draw: no destination";
        return false;
    }
    impl.layers.Commit();
    // The update's rectangle in layer units (view_draw: the view's rectangle rounded outward, not times the scale): the destination's
    // size over the scale, rounded up.
    const Render::Bounds layerBounds {0, 0, static_cast<int>(std::ceil(impl.bounds.w / impl.scale)), static_cast<int>(std::ceil(impl.bounds.h / impl.scale))};
    Render::Update update(layerBounds);
    update.SetTime(timeSeconds);
    update.AddContext(impl.layers);
    if (!impl.underChanged.Empty()) {
        Render::Region changed;
        for (const Render::Bounds& b : impl.underChanged.Rects()) {
            const int x = static_cast<int>(std::floor(b.x / impl.scale)), y = static_cast<int>(std::floor(b.y / impl.scale));
            changed.Unite(Render::Bounds {x, y, static_cast<int>(std::ceil((b.x + b.w) / impl.scale)) - x, static_cast<int>(std::ceil((b.y + b.h) / impl.scale)) - y});
        }
        update.InvalidateUnder(changed);
        impl.underChanged = Render::Region();
    }
    update.AddedAllContexts();
    if (impl.isNew) update.Invalidate(layerBounds);
    if (drawn != nullptr) drawn->parts = impl.renderer->DeviceClip(update.Damage());
    update.UniteDamage(impl.swap.Begin(0, impl.isNew, update.Damage(), layerBounds));
    update.JoinDamage(kWaste);
    impl.isNew = false;
    if (drawn != nullptr) {
        drawn->presented = impl.renderer->DeviceClip(Render::Region(impl.swap.Presented())).GetBounds();
        drawn->nextTime = update.NextTime();
        drawn->parts.Intersect(impl.bounds);
        drawn->drew = !update.Damage().Empty();
    }
    // What a frame that failed was to draw is still owed: the next one draws the whole window.
    impl.isNew = true;
    const bool rendered = impl.renderer->Render(update, error);
    impl.isNew = !rendered;
    if (drawn != nullptr) drawn->nextTime = std::min(drawn->nextTime, impl.renderer->LumaDue());
    return rendered;
}

//@own: the whole window damage at the next frame
void WindowRenderer::Invalidate() { impl_->isNew = true; }

//@own: the corner's coverage as a constant range, made when it changes (a scale or a radius), outside a frame
bool WindowRenderer::PrepareMask(std::string* error) {
    Impl& impl = *impl_;
    if (!impl.maskDirty) return true;
    if (impl.mask) impl.context->ReleaseConstant(*impl.mask);
    impl.mask.reset();
    if (!impl.coverage.empty()) {
        // The corner's coverage, then each state's rim of the same side after it (Arguments::borderAt).
        std::vector<float> range = impl.coverage;
        for (const Impl::Border& border : impl.borders)
            if (border.coverage.size() == impl.coverage.size()) range.insert(range.end(), border.coverage.begin(), border.coverage.end());
        impl.mask = impl.context->CreateConstant(std::as_bytes(std::span<const float>(range)), error);
        if (!impl.mask) return false;
    }
    impl.maskDirty = false;
    return true;
}

//@own: a rectangle of the destination converted into `tile`
bool WindowRenderer::HandOff(const Render::Bounds& rect, GpuSurface& tile, std::string* error) {
    return impl_->under != nullptr ? ConvertOver(rect, tile, error) : Convert(rect, tile, 0, 0, -1, error);
}

//@own: Convert for a window that is seen through: what is under it goes to the kernel with its texels, no corner and no shadow
bool WindowRenderer::ConvertOver(const Render::Bounds& rect, GpuSurface& tile, std::string* error) {
    Impl& impl = *impl_;
    const Render::Surface* const under = impl.context->SurfaceOf(impl.under);
    if (impl.destination == nullptr || under == nullptr || rect.w <= 0 || rect.h <= 0 || rect.w > tile.Width() || rect.h > tile.Height()) {
        if (error != nullptr) *error = "WindowRenderer::HandOff: no destination, nothing under it, or the rectangle does not fit the tile";
        return false;
    }
    const std::uint32_t count = static_cast<std::uint32_t>(rect.w) * static_cast<std::uint32_t>(rect.h);
    Render::Frame* const frame = impl.context->BeginFrame(error, &tile);
    if (frame == nullptr) return false;
    const auto scratch = [&](std::size_t bytes) { return frame->Allocate(Render::Arena::Scratch, bytes, 16); };
    const std::optional<Render::BufferRange> window = scratch(std::size_t {count} * 4), halves = scratch(std::size_t {count} * 8);
    // Only a blend in linear light asks what is under it.
    const std::optional<Render::BufferRange> below = impl.linear ? scratch(std::size_t {count} * 4) : window;
    bool done = window && below && halves && frame->CopyFromSurface(impl.destination, 0, rect, *window) && (!impl.linear || frame->CopyFromSurface(under, 0, rect, *below));
    if (done) {
        const Render::BufferRange buffers[4] = {*window, *below, *halves, impl.opaque};
        const std::uint32_t constants[2] = {count, impl.linear ? 1u : 0u};
        done = frame->Dispatch(impl.overKernel, buffers, std::as_bytes(std::span {constants}), (count + 63u) / 64u, 1) && frame->CopyToPresent(*halves, 0, 0, rect.w, rect.h);
    }
    std::string why;
    if (impl.context->EndFrame(Render::FrameEnd::Submit, &why) && done) return true;
    if (error != nullptr) *error = !why.empty() ? why : "WindowRenderer::HandOff: the buffers could not be made";
    return false;
}

//@own: the shadow layer at its smallest as a constant range, in the place of the one before
bool WindowRenderer::SetShadow(int state, const Window::NinePatch& patch, const ShadowMargins& margins, std::string* error) {
    Impl& impl = *impl_;
    const Image smallest = Window::ComposeNinePatch(patch, patch.capLeft + 1 + patch.capRight, patch.capTop + 1 + patch.capBottom);
    const std::optional<Render::BufferRange> made = impl.context->CreateConstant(std::as_bytes(std::span<const float>(smallest.rgba)), error);
    if (!made) return false;
    Impl::Shadow& shadow = impl.shadows[static_cast<std::size_t>(state)];
    if (shadow.layer) impl.context->ReleaseConstant(*shadow.layer);
    shadow = {made, patch.capLeft, patch.capTop, patch.capRight, patch.capBottom, margins};
    return true;
}

//@own: a rectangle of the shadow layer, the window over it, converted into `tile`
bool WindowRenderer::HandOffShadowed(int state, const Render::Bounds& rect, GpuSurface& tile, std::string* error) {
    return Convert(rect, tile, 0, 0, state, error);
}

//@own: the same, or the window alone, written where it lies in a surface of the whole window
bool WindowRenderer::HandOffAt(int state, const Render::Bounds& rect, GpuSurface& window, int x, int y, std::string* error) {
    return Convert(rect, window, x, y, state, error);
}

//@own: a hand-off's frame, the tile its present surface: the texels of the window's part of the rectangle copied into scratch, DestinationHalves over them (and the shadow) into scratch, the half texels copied into the tile (R10: LinearHalves with its source changed from staged floats to BGRA8 texels); for a surface of the screen's bytes WindowTexels in its place
bool WindowRenderer::Convert(const Render::Bounds& rect, GpuSurface& tile, int toX, int toY, int shadowState, std::string* error) {
    Impl& impl = *impl_;
    const auto fail = [&](const char* why) {
        if (error != nullptr) *error = why;
        return false;
    };
    const bool shadowed = shadowState >= 0, bytes = tile.Format() == VK_FORMAT_B8G8R8A8_UNORM;
    const Impl::Shadow shadow = shadowed ? impl.shadows[static_cast<std::size_t>(shadowState)] : Impl::Shadow {};
    if (impl.destination == nullptr || (shadowed && !shadow.layer)) return fail("WindowRenderer::HandOff: no destination or no shadow");
    const ShadowMargins margins = shadow.margins;
    const int width = impl.bounds.w + margins.left + margins.right, height = impl.bounds.h + margins.top + margins.bottom;
    if (shadowed && (width < shadow.capLeft + shadow.capRight || height < shadow.capTop + shadow.capBottom))
        return fail("WindowRenderer::HandOff: the layer is smaller than the shadow's corners together");
    if (rect.w <= 0 || rect.h <= 0 || rect.x < 0 || rect.y < 0 || rect.x + rect.w > width || rect.y + rect.h > height ||
        toX < 0 || toY < 0 || toX + rect.w > tile.Width() || toY + rect.h > tile.Height())
        return fail("WindowRenderer::HandOff: the rectangle leaves the layer or does not fit the tile");
    if (!PrepareMask(error)) return false;
    // The window's part of the rectangle, in the window: the whole of it without a shadow.
    const int x0 = std::max(rect.x - margins.left, 0), y0 = std::max(rect.y - margins.top, 0);
    const int x1 = std::min(rect.x + rect.w - margins.left, impl.bounds.w), y1 = std::min(rect.y + rect.h - margins.top, impl.bounds.h);
    const Render::Bounds part = x1 > x0 && y1 > y0 ? Render::Bounds {x0, y0, x1 - x0, y1 - y0} : Render::Bounds {};
    const std::size_t pixels = static_cast<std::size_t>(rect.w) * static_cast<std::size_t>(rect.h);
    const std::size_t partPixels = static_cast<std::size_t>(part.w) * static_cast<std::size_t>(part.h);
    Render::Frame* frame = impl.context->BeginFrame(error, &tile);
    if (frame == nullptr) return false;
    const std::optional<Render::BufferRange> texels = frame->Allocate(Render::Arena::Scratch, std::max<std::size_t>(partPixels, 1) * 4, 16);
    const std::optional<Render::BufferRange> halves = frame->Allocate(Render::Arena::Scratch, pixels * (bytes ? 4 : 8), 16);
    bool done = texels && halves && (partPixels == 0 || frame->CopyFromSurface(impl.destination, 0, part, *texels));
    if (done) {
        // A stand-in range, the exceptions, for the binding of a mask or a shadow that does not apply.
        const Render::BufferRange buffers[6] = {*texels, impl.exceptions, *halves, impl.mask ? *impl.mask : impl.exceptions, impl.opaque,
                                                shadowed ? *shadow.layer : impl.exceptions};
        Arguments arguments;
        arguments.originX = rect.x, arguments.originY = rect.y;
        arguments.layerWidth = width, arguments.layerHeight = height;
        arguments.windowX = margins.left, arguments.windowY = margins.top;
        arguments.windowWidth = impl.bounds.w, arguments.windowHeight = impl.bounds.h;
        arguments.partX = part.x, arguments.partY = part.y, arguments.partWidth = part.w, arguments.partHeight = part.h;
        arguments.capLeft = shadow.capLeft, arguments.capTop = shadow.capTop, arguments.capRight = shadow.capRight, arguments.capBottom = shadow.capBottom;
        arguments.count = static_cast<std::uint32_t>(pixels);
        arguments.width = static_cast<std::uint32_t>(rect.w);
        arguments.cap = impl.mask ? impl.cap : 0;
        arguments.side = impl.mask ? impl.side : 0;
        arguments.shadowed = shadowed ? 1u : 0u;
        if (impl.mask) {
            const int state = shadowed ? shadowState : impl.activeState;
            int at = static_cast<int>(impl.coverage.size());
            for (int k = 0; k < 2; ++k) {
                const Impl::Border& border = impl.borders[static_cast<std::size_t>(k)];
                if (border.coverage.size() != impl.coverage.size()) continue;
                if (k == state) {
                    arguments.borderAt = at;
                    for (int c = 0; c < 4; ++c) arguments.borderColor[c] = std::bit_cast<std::uint32_t>(border.color[c]);
                }
                at += static_cast<int>(border.coverage.size());
            }
        }
        const Render::BufferRange texelBuffers[4] = {buffers[0], buffers[2], buffers[3], buffers[5]};
        const auto constants = std::as_bytes(std::span {&arguments, 1});
        const std::uint32_t groups = (arguments.count + 63u) / 64u;
        done = (bytes ? frame->Dispatch(impl.texelsKernel, texelBuffers, constants, groups, 1) : frame->Dispatch(impl.kernel, buffers, constants, groups, 1)) &&
               frame->CopyToPresent(*halves, toX, toY, rect.w, rect.h);
    }
    std::string why;
    if (!impl.context->EndFrame(Render::FrameEnd::Submit, &why) || !done) {
        if (error != nullptr) *error = !why.empty() ? why : "WindowRenderer::HandOff: the buffers could not be made";
        return false;
    }
    return true;
}

//@own: the destination's texels as RGBA floats
bool WindowRenderer::ReadBack(Image& out, std::string* error) {
    Impl& impl = *impl_;
    if (impl.destination == nullptr) {
        if (error != nullptr) *error = "WindowRenderer::ReadBack: no destination";
        return false;
    }
    std::vector<float> rgba;
    if (!impl.context->ReadBack(impl.destination, 0, impl.bounds, rgba, error)) return false;
    out = Image::Make(impl.bounds.w, impl.bounds.h);
    out.rgba = std::move(rgba);
    return true;
}

} // namespace Glassier::Platform
