#include "Render/Renderer.h"

#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>
#include "Render/Graph.h"
#include <Glassier/Render/Kernel.h>
#include "Render/Tree.h"
#include "Render/Update.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <span>
#include <vector>
#include <stdexcept>

// Renderer::render (0x18de058c0) with the driver's frame around it (-[CARenderer render], endFrame, collect).

namespace Glassier::Render {

//@own: the renderer bound to its context (CARenderer's priv holds the context and the renderer)
std::unique_ptr<Renderer> Renderer::Create(Context& context) { return std::unique_ptr<Renderer>(new Renderer(context)); }

//@own: the backdrops' surfaces given back to the context with the renderer
Renderer::~Renderer() { backdrops_.Sweep(context_, true); }

//@own: the destination CARenderer is given (its _destination), kept by the caller
void Renderer::SetDestination(Surface* destination) { destination_ = destination; }

// The scale fields (+48, +56..+200, +208, +212) as set_device_scale writes them, only when the scale is not the one held. The
// transform is the identity with its two diagonal entries (+56, +96) the scale; its own scale and reciprocal (+184, +192); its flag byte
// keeps the bits above bit 4 (0xE0) and takes bit 3 when the scale is not 1. The integral scale is the scale truncated when it is an
// integer, else 0; +212 is whether it is above 1.
//@re D QuartzCore __ZN2CA3OGL8Renderer16set_device_scaleEd
void Renderer::SetDeviceScale(double scale) {
    if (scale == scale_) return;
    Material::Filter::Transform t;
    t.m[0] = t.m[5] = scale;
    t.m[10] = t.m[15] = 1.0;
    t.scale = scale;
    t.scale_recip = 1.0 / scale;
    t.flags = static_cast<std::uint8_t>((transform_.flags & 0xE0u) | (scale == 1.0 ? 0u : Material::Filter::Transform::kScale));
    transform_ = t;
    scale_ = scale;
    integral_ = scale == std::trunc(scale) ? static_cast<int>(scale) : 0;
    integralAboveOne_ = integral_ > 1;
}

// The grid a luma sample's time is brought to: the quarter of a second at or after it.
//@re D QuartzCore __ZN2CA3OGL20update_backdrop_lumaERNS0_8RendererE
static double LumaGrid(double x) {
    const double rounded = std::round(x * 4.0) * 0.25;
    return rounded <= x ? std::ceil(x * 4.0 + 0.04) * 0.25 : rounded;
}

// The update's records, newest first: a backdrop that tracks its luma, captured again since its last sample and due (its time no more
// than 0.035 after the update's), is measured over its whole capture (lumaSubrect is the zero rectangle; allowsFilteredLuma is not
// taken), ten at most an update; the first sample waits for the grid. calculate_average_luma's compute path and its completion: the
// texels' sum S, luma = (0.2126 S.r + 0.7152 S.g + 0.0722 S.b) / S.a (the factor is 1 for a surface that is not EDR), -1 without alpha;
// then the block: round(x * 64) / 64, a negative one dropped (the blend with the region's earlier samples needs the window server's
// clip, group+728, which no backdrop has here).
//@re D QuartzCore __ZN2CA3OGL20update_backdrop_lumaERNS0_8RendererE
bool Renderer::UpdateBackdropLuma(Update& update, std::string* error) {
    struct Asked {
        BackdropState* state = nullptr;
        BufferRange sums;
        std::uint32_t rows = 0;
    };
    std::vector<Asked> asked;
    Frame* frame = nullptr;
    lumaDue_ = 1.0 / 0.0;
    const std::vector<BackdropEntry>& records = update.Backdrops();
    for (auto it = records.rbegin(); it != records.rend(); ++it) {
        if (it->node == nullptr || !it->node->backdrop || !it->node->layer) continue;
        const BackdropRecord& record = it->node->layer->fields.backdrop;
        if ((record.flags & BackdropRecord::kTracksLuma) == 0) continue;
        BackdropState& state = *it->node->backdrop;
        const BackdropBuffer* const buffer = backdrops_.Find(&state);
        if (buffer == nullptr || buffer->capture == nullptr) continue;
        if (buffer->count == state.lumaCount) continue;
        if (state.lumaTime - update.Time() > 0.035) {
            lumaDue_ = std::min(lumaDue_, state.lumaTime);
            continue;
        }
        if (state.lumaTime == 0.0) {
            state.lumaTime = LumaGrid(update.Time());
            lumaDue_ = std::min(lumaDue_, state.lumaTime);
            continue;
        }
        const double rate = std::isnan(record.lumaUpdateRate) ? 0.25 : record.lumaUpdateRate;
        const double next = std::round((state.lumaTime + rate) * 4.0) * 0.25;
        state.lumaTime = next > state.lumaTime ? next : std::ceil(state.lumaTime * 4.0 + 0.04) * 0.25;
        state.lumaCount = buffer->count;
        if (asked.size() > 9) continue;
        const Surface* const surface = buffer->capture;
        const std::uint32_t width = static_cast<std::uint32_t>(surface->bounds.w), rows = static_cast<std::uint32_t>(surface->bounds.h);
        if (width == 0 || rows == 0) continue;
        const std::optional<KernelId> kernel = KernelRegistry::Find("SumLuma");
        if (!kernel) continue;
        if (frame == nullptr) frame = context_.BeginFrame(error);
        if (frame == nullptr) return false;
        const std::uint32_t arguments[3] = {width, rows, surface->format == PixelFormat::Bgra8Unorm ? 0u : surface->format == PixelFormat::Rgba16Float ? 1u : 2u};
        const std::uint64_t texelBytes = surface->format == PixelFormat::Bgra8Unorm ? 4 : 8;
        const std::optional<BufferRange> texels = frame->Allocate(Arena::Scratch, std::uint64_t {width} * rows * texelBytes, 16);
        const std::optional<BufferRange> sums = frame->Allocate(Arena::Read, std::uint64_t {rows} * 16, 16);
        if (!texels || !sums || !frame->CopyFromSurface(surface, 0, {0, 0, surface->bounds.w, surface->bounds.h}, *texels)) continue;
        const BufferRange buffers[2] = {*texels, *sums};
        if (!frame->Dispatch(*kernel, buffers, std::as_bytes(std::span {arguments}), (rows + 63) / 64, 1)) continue;
        asked.push_back({&state, *sums, rows});
    }
    if (frame == nullptr) return true;
    if (!context_.EndFrame(FrameEnd::Wait, error)) return false;
    for (const Asked& one : asked) {
        const std::span<const std::byte> bytes = context_.Read(one.sums);
        if (bytes.size() < std::size_t {one.rows} * 16) continue;
        double sum[4] {};
        for (std::uint32_t row = 0; row < one.rows; ++row) {
            float texel[4];
            std::memcpy(texel, bytes.data() + std::size_t {row} * 16, 16);
            for (int k = 0; k < 4; ++k) sum[k] += texel[k];
        }
        const float luma = sum[3] > 0.0 ? static_cast<float>((0.2126 * sum[0] + 0.7152 * sum[1] + 0.0722 * sum[2]) / sum[3]) : -1.0f;
        const float sent = std::round(luma * 64.0f) * 0.015625f;
        if (sent < 0.0f) continue;
        // A sample that differs is for the layer's owner to take: at the next frame.
        if (one.state->luma != std::optional<float>(sent)) lumaDue_ = std::min(lumaDue_, update.Time());
        one.state->luma = sent, ++one.state->lumaSamples;
    }
    return true;
}

// Renderer::render's clip (~252-363): at +208 == 0 (a fractional scale) the damage's bounds times the scale, rounded outward, with
// no translation; at +208 == 1 with +212 clear the shape as it is; else (+208 > 1) translated by (+216, +220), which this port
// leaves at (0, 0), and scaled by +208.
//@re D QuartzCore __ZN2CA3OGL8Renderer6renderEPKNS_6Render6UpdateEmPNS_13CASharedEventE
Region Renderer::DeviceClip(const Region& damage) const {
    if (integral_ == 0) {
        if (damage.Empty()) return damage;
        const Bounds b = damage.GetBounds();
        const int x0 = static_cast<int>(std::floor(b.x * scale_)), y0 = static_cast<int>(std::floor(b.y * scale_));
        const int x1 = static_cast<int>(std::ceil((b.x + b.w) * scale_)), y1 = static_cast<int>(std::ceil((b.y + b.h) * scale_));
        return Region(Bounds {x0, y0, x1 - x0, y1 - y0});
    }
    if (integral_ == 1 && !integralAboveOne_) return damage;
    Region out;
    for (const Bounds& r : damage.Rects()) out.Unite(Bounds {r.x * integral_, r.y * integral_, r.w * integral_, r.h * integral_});
    return out;
}

// An empty damage returns before anything is begun (-[CARenderer render], 0x18ddb52fc). Else the clip is the damage met
// with the destination's bounds (Renderer+24, its bounds Renderer+32, which cull the tree nodes); the destination is
// pushed with its pixels loaded; the graph is prepared, its regions found and drawn; the frame is submitted (endFrame's
// flush) and the context collected once (Renderer::collect). The clear of what no opaque root covers is under the
// context's feature 0x400 (SetClearsUncovered), which only view_draw sets.
//@re D QuartzCore __ZN2CA3OGL8Renderer6renderEPKNS_6Render6UpdateEmPNS_13CASharedEventE
bool Renderer::Render(Update& update, std::string* error) {
    if (rendering_) return true;
    if (destination_ == nullptr) {
        if (error != nullptr) *error = "Renderer::Render: no destination";
        return false;
    }
    Region clip = DeviceClip(update.Damage());
    clip.Intersect(destination_->bounds);
    if (clip.Empty()) return UpdateBackdropLuma(update, error);

    Frame* frame = context_.BeginFrame(error);
    if (frame == nullptr) return false;
    rendering_ = true;
    try {
        Draw(*frame, update, clip);
    } catch (...) {
        // A path not read, named by what was thrown: the frame is closed with nothing submitted, and its caller hears of it.
        std::string dropped;
        context_.EndFrame(FrameEnd::Submit, &dropped);
        Forget();
        rendering_ = false;
        throw;
    }
    bool ended = context_.EndFrame(FrameEnd::Submit, error);
    if (!ended) Forget();
    if (ended) ended = UpdateBackdropLuma(update, error);
    backdrops_.Sweep(context_);
    shadows_.Sweep();
    context_.Collect();
    rendering_ = false;
    return ended;
}

//@own: the kept captures and shadow images whose commands were dropped with their frame, made again by the next one
void Renderer::Forget() {
    backdrops_.Sweep(context_, true);
    shadows_.Clear();
}

//@own: Renderer::render's drawing inside its frame, whose state goes back as it was when it is left by an exception
void Renderer::Draw(Frame& into, Update& update, const Region& clip) {
    const Frame::Guard guard(into);
    Frame* const frame = &into;
    frame->SetUnder(context_.SurfaceOf(under_));
    frame->PushSurface(destination_, false, 0);
    frame->ArrayStartChecked();
    // Renderer+32, which prepare_layer culls the tree nodes' bounds (layer units) by: the clip's bounds back through the scale under
    // +212 (~361-400), rounded outward. A fractional scale has +212 clear and is not taken back there; it is here, or layers past
    // the rectangle's units would be culled.
    Bounds culls = clip.GetBounds();
    if (scale_ != 1.0) {
        const double x0 = std::floor(culls.x / scale_), y0 = std::floor(culls.y / scale_);
        const double x1 = std::ceil((culls.x + culls.w) / scale_), y1 = std::ceil((culls.y + culls.h) / scale_);
        culls = {static_cast<int>(x0), static_cast<int>(y0), static_cast<int>(x1 - x0), static_cast<int>(y1 - y0)};
    }
    Graph graph(culls);
    graph.SetContext(&context_);
    graph.SetDeviceTransform(&transform_);
    graph.SetShadows(&shadows_);
    graph.SetIntegralScale(integral_, integralAboveOne_);
    graph.SetBackdrops(&backdrops_, DeviceClip(Region(update.GetBounds())).GetBounds(), update.Seed(), update.Time(), &update.BackdropClips());
    graph.Prepare(update.Roots(), clip);
    if (clearsUncovered_) {
        // Renderer::render's clear takes the shape as it is at a fractional scale, which no Mac's display has: it would clear layer units
        // as pixels. Here it goes through the clip's own rounding outward; what it clears beyond the shape is drawn again right after.
        Region cleared = DeviceClip(update.Uncovered());
        cleared.Intersect(clip);
        graph.ClearShape(*frame, cleared);
    }
    graph.Render(*frame);
    frame->PopSurface();
}

} // namespace Glassier::Render
