#include "WaylandPopup.h"

#include "SwapchainWindow.h"
#include "WaylandHandle.h"

#include <Glassier/Material/ContinuousCorner.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/GpuSurface.h>
#include <Glassier/Runtime/Timing.h>
#include <Glassier/Window/FrameKit.h>
#include <Glassier/Window/Metrics.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <exception>
#include <limits>
#include <utility>

#include <alpha-modifier-v1-client-protocol.h>
#include <viewporter-client-protocol.h>
#include <wayland-client.h>
#include <xdg-shell-client-protocol.h>

namespace Glassier::Platform {

namespace {

//@own: the steady clock in seconds
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

//@own: an error's text, and false
bool Fail(std::string* error, std::string what) {
    if (error != nullptr) *error = std::move(what);
    return false;
}

//@own: everything written so far seen by what follows
void Settle(VkCommandBuffer commands) {
    VkMemoryBarrier2 all{};
    all.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    all.srcStageMask = all.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    all.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
    all.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &all;
    vkCmdPipelineBarrier2(commands, &dependency);
}

} // namespace

struct WaylandPopup::Impl {
    std::shared_ptr<GpuDevice> gpu;
    Globals globals;
    std::function<void()> dismissed;

    std::optional<PopupRequest> request;   // while it is open
    Parent parent;
    double scale = 1.0;
    bool grabs = false, takesPointer = false;
    Point pivot{};
    double by = 1.0, opacity = 1.0;
    double fadeStart = 0.0, fadeSeconds = 0.0;
    bool fading = false;

    std::unique_ptr<WindowRenderer> renderer;
    Image corner, shadow;                          // what the renderer has
    double cornerScale = 0.0;
    std::unique_ptr<GpuSurface> picture, canvas;   // the frame with its shadow; the surface, the picture in it under the effect
    int bodyWidth = 0, bodyHeight = 0;

    // Where it lies: `outer` its geometry in whole body points, the margins around it in points, the picture's corner in the canvas in pixels.
    struct Place {
        Rect outer{};
        int left = 0, top = 0, right = 0, bottom = 0;
        int x = 0, y = 0, canvasWidth = 0, canvasHeight = 0;
    };
    Place place;

    Owned<wl_surface, wl_surface_destroy> surface;
    Owned<wp_viewport, wp_viewport_destroy> viewport;
    Owned<wp_alpha_modifier_surface_v1, wp_alpha_modifier_surface_v1_destroy> alpha;
    Owned<xdg_surface, xdg_surface_destroy> shell;
    Owned<xdg_popup, xdg_popup_destroy> popup;
    std::unique_ptr<SwapchainWindow> swapchain;
    Owned<wl_callback, wl_callback_destroy> frameCallback;
    Point asked{}, coming{}, shift{};
    bool configured = false, dirty = false;

    Place PlaceOf(const PopupRequest& at) const;
    Owned<xdg_positioner, xdg_positioner_destroy> Positioner();
    bool MakeSurface(std::optional<std::uint32_t> grab, std::string* error);
    void Destroy();
    bool Draw(std::string* error);
    bool Compose(std::string* error);
    bool Present(std::string* error);
};

// Edges on points that are whole pixels too, where the scale allows it: the picture keeps the screen's grid.
//@own: the geometry of the popup's room and its margins
WaylandPopup::Impl::Place WaylandPopup::Impl::PlaceOf(const PopupRequest& at) const {
    const int step = PointStep(scale);
    const Rect room = at.room.value_or(at.frame);
    const Margins& m = at.shadow.marginPx;
    const auto below = [&](double v) { return std::floor(v / step + 1e-6) * step; };
    const auto above = [&](double v) { return std::ceil(v / step - 1e-6) * step; };
    Place to;
    to.outer.x = below(std::min(room.x, at.frame.x)), to.outer.y = below(std::min(room.y, at.frame.y));
    to.outer.width = std::max(above(std::max(room.x + room.width, at.frame.x + at.frame.width)) - to.outer.x, 1.0);
    to.outer.height = std::max(above(std::max(room.y + room.height, at.frame.y + at.frame.height)) - to.outer.y, 1.0);
    const auto margin = [&](double pixels) { return static_cast<int>(above(std::ceil(pixels) / scale)); };
    to.left = margin(m.left), to.top = margin(m.top), to.right = margin(m.right), to.bottom = margin(m.bottom);
    const auto pixels = [&](double points) { return static_cast<int>(std::lround(points * scale)); };
    to.x = pixels(at.frame.x - to.outer.x + to.left) - static_cast<int>(m.left), to.y = pixels(at.frame.y - to.outer.y + to.top) - static_cast<int>(m.top);
    to.canvasWidth = pixels(to.left + to.outer.width + to.right), to.canvasHeight = pixels(to.top + to.outer.height + to.bottom);
    return to;
}

// A popup out of another keeps beside it: where the screen ends it goes to the other side. One of the window's only slides.
//@own: where the popup is asked for, and what the compositor may do to keep it on the screen
Owned<xdg_positioner, xdg_positioner_destroy> WaylandPopup::Impl::Positioner() {
    Owned<xdg_positioner, xdg_positioner_destroy> to(xdg_wm_base_create_positioner(globals.shell));
    const Rect &over = parent.geometry, &at = place.outer;
    asked = {at.x - over.x, at.y - over.y};
    const auto whole = [](double v) { return static_cast<int>(std::lround(v)); };
    xdg_positioner_set_size(to.get(), whole(at.width), whole(at.height));
    // The anchor may not leave the parent; what is past it goes into the offset.
    const double anchorY = std::clamp(asked.y, 0.0, std::max(over.height - 1.0, 0.0));
    std::uint32_t may = XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_NONE;
    if (parent.popup) {
        const bool rightSide = asked.x + at.width * 0.5 > over.width * 0.5;
        xdg_positioner_set_anchor_rect(to.get(), 0, whole(anchorY), whole(over.width), 1);
        xdg_positioner_set_anchor(to.get(), rightSide ? XDG_POSITIONER_ANCHOR_TOP_RIGHT : XDG_POSITIONER_ANCHOR_TOP_LEFT);
        xdg_positioner_set_gravity(to.get(), rightSide ? XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT : XDG_POSITIONER_GRAVITY_BOTTOM_LEFT);
        xdg_positioner_set_offset(to.get(), whole(rightSide ? asked.x - over.width : asked.x + at.width), whole(asked.y - anchorY));
        may = XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_FLIP_X | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y;
    } else {
        const double anchorX = std::clamp(asked.x, 0.0, std::max(over.width - 1.0, 0.0));
        xdg_positioner_set_anchor_rect(to.get(), whole(anchorX), whole(anchorY), 1, 1);
        xdg_positioner_set_anchor(to.get(), XDG_POSITIONER_ANCHOR_TOP_LEFT);
        xdg_positioner_set_gravity(to.get(), XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
        xdg_positioner_set_offset(to.get(), whole(asked.x - anchorX), whole(asked.y - anchorY));
        may = XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y;
    }
    if (request && request->passes) may = XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_NONE;
    xdg_positioner_set_constraint_adjustment(to.get(), may);
    return to;
}

//@own: the surface with its role, committed bare so the compositor configures it
bool WaylandPopup::Impl::MakeSurface(std::optional<std::uint32_t> grab, std::string* error) {
    surface.reset(wl_compositor_create_surface(globals.compositor));
    viewport.reset(wp_viewporter_get_viewport(globals.viewporter, surface.get()));
    if (globals.alphas != nullptr) alpha.reset(wp_alpha_modifier_v1_get_surface(globals.alphas, surface.get()));
    shell.reset(xdg_wm_base_get_xdg_surface(globals.shell, surface.get()));
    static constexpr xdg_surface_listener configures = {[](void* data, xdg_surface* of, std::uint32_t serial) {
        auto& impl = *static_cast<Impl*>(data);
        xdg_surface_ack_configure(of, serial);
        impl.shift = {impl.parent.shift.x + impl.coming.x - impl.asked.x, impl.parent.shift.y + impl.coming.y - impl.asked.y};
        impl.configured = impl.dirty = true;
    }};
    xdg_surface_add_listener(shell.get(), &configures, this);
    popup.reset(xdg_surface_get_popup(shell.get(), parent.shell, Positioner().get()));
    static constexpr xdg_popup_listener popups = {
        [](void* data, xdg_popup*, std::int32_t x, std::int32_t y, std::int32_t, std::int32_t) { static_cast<Impl*>(data)->coming = {static_cast<double>(x), static_cast<double>(y)}; },
        [](void* data, xdg_popup*) { static_cast<Impl*>(data)->dismissed(); },
        [](void*, xdg_popup*, std::uint32_t) {},
    };
    xdg_popup_add_listener(popup.get(), &popups, this);
    grabs = grab.has_value() && globals.seat != nullptr;
    if (grabs) xdg_popup_grab(popup.get(), globals.seat, *grab);
    wl_surface_commit(surface.get());
    swapchain = SwapchainWindow::Create(gpu, globals.display, surface.get(), error);
    return swapchain != nullptr;
}

//@own: the surface gone, what it was drawn from kept for the next
void WaylandPopup::Impl::Destroy() {
    frameCallback.reset(), swapchain.reset(), popup.reset(), shell.reset(), alpha.reset(), viewport.reset(), surface.reset();
    configured = dirty = grabs = false;
    shift = {};
}

//@own: the layers brought to their state and drawn over their shadow
bool WaylandPopup::Impl::Draw(std::string* error) {
    constexpr int kLargestDispatch = 64 * 65535;   // the texels a hand-off's one dispatch may have
    if (!request) return true;
    // What the draw does not support is thrown by name, and an exception may not cross the reading of the events.
    try {
        if (!request->layers(*renderer, scale, error)) return false;
        WindowRenderer::Drawn drawn;
        if (!renderer->Draw(Now(), &drawn, error)) return false;
    } catch (const std::exception& e) {
        return Fail(error, e.what());
    }
    const Margins& m = request->shadow.marginPx;
    const int width = bodyWidth + static_cast<int>(m.left + m.right), height = bodyHeight + static_cast<int>(m.top + m.bottom);
    if (!picture || picture->Width() != width || picture->Height() != height) {
        picture.reset();
        if (!(picture = GpuSurface::Create(gpu, width, height, error, GpuSurface::Kind::Screen))) return false;
    }
    const int rows = std::max(1, kLargestDispatch / width);
    for (int y = 0; y < height; y += rows)
        if (!renderer->HandOffAt(shadow.width > 0 ? 0 : -1, {0, y, width, std::min(rows, height - y)}, *picture, 0, y, error)) return false;
    dirty = true;
    return true;
}

// The effect is the compositor's on Windows; here the picture is scaled as it is put on the surface, and the compositor fades it.
//@own: the picture on the surface's canvas, scaled about the pivot
bool WaylandPopup::Impl::Compose(std::string* error) {
    if (!canvas || canvas->Width() != place.canvasWidth || canvas->Height() != place.canvasHeight) {
        canvas.reset();
        if (!(canvas = GpuSurface::Create(gpu, place.canvasWidth, place.canvasHeight, error, GpuSurface::Kind::Screen))) return false;
    }
    const Margins& m = request ? request->shadow.marginPx : Margins{};
    const double aboutX = place.x + m.left + pivot.x * scale, aboutY = place.y + m.top + pivot.y * scale;
    // One axis: the picture's part that stays on the canvas, and where it goes.
    struct Span {
        int from0, from1, to0, to1;
    };
    const auto along = [&](int at, int size, int limit, double about) {
        const double start = about + (at - about) * by, length = size * by;
        const int to0 = std::clamp(static_cast<int>(std::lround(start)), 0, limit), to1 = std::clamp(static_cast<int>(std::lround(start + length)), 0, limit);
        const auto back = [&](int to) { return std::clamp(static_cast<int>(std::lround((to - start) / std::max(length, 1.0) * size)), 0, size); };
        return Span{back(to0), back(to1), to0, to1};
    };
    const Span x = along(place.x, picture->Width(), canvas->Width(), aboutX), y = along(place.y, picture->Height(), canvas->Height(), aboutY);
    return canvas->Render(
        [&](VkCommandBuffer commands) {
            const VkClearColorValue nothing{};
            const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            Settle(commands);
            vkCmdClearColorImage(commands, canvas->Image(), VK_IMAGE_LAYOUT_GENERAL, &nothing, 1, &all);
            Settle(commands);
            if (x.from1 <= x.from0 || y.from1 <= y.from0 || x.to1 <= x.to0 || y.to1 <= y.to0) return;
            VkImageBlit part{};
            part.srcSubresource = part.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            part.srcOffsets[0] = {x.from0, y.from0, 0}, part.srcOffsets[1] = {x.from1, y.from1, 1};
            part.dstOffsets[0] = {x.to0, y.to0, 0}, part.dstOffsets[1] = {x.to1, y.to1, 1};
            const bool same = x.from1 - x.from0 == x.to1 - x.to0 && y.from1 - y.from0 == y.to1 - y.to0;
            vkCmdBlitImage(commands, picture->Image(), VK_IMAGE_LAYOUT_GENERAL, canvas->Image(), VK_IMAGE_LAYOUT_GENERAL, 1, &part, same ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
            Settle(commands);
        },
        error);
}

//@own: the canvas on the screen, with what the commit says of the surface
bool WaylandPopup::Impl::Present(std::string* error) {
    if (!picture || !Compose(error)) return false;
    const int width = static_cast<int>(place.outer.width), height = static_cast<int>(place.outer.height);
    wp_viewport_set_destination(viewport.get(), place.left + width + place.right, place.top + height + place.bottom);
    xdg_surface_set_window_geometry(shell.get(), place.left, place.top, width, height);
    const Owned<wl_region, wl_region_destroy> takes(wl_compositor_create_region(globals.compositor));
    if (takesPointer && request) {
        const Rect& f = request->frame;
        const int x = static_cast<int>(std::floor(f.x - place.outer.x)), y = static_cast<int>(std::floor(f.y - place.outer.y));
        wl_region_add(takes.get(), place.left + x, place.top + y, static_cast<int>(std::ceil(f.x + f.width - place.outer.x)) - x, static_cast<int>(std::ceil(f.y + f.height - place.outer.y)) - y);
    }
    wl_surface_set_input_region(surface.get(), takes.get());
    if (alpha) wp_alpha_modifier_surface_v1_set_multiplier(alpha.get(), static_cast<std::uint32_t>(std::lround(std::clamp(opacity, 0.0, 1.0) * std::numeric_limits<std::uint32_t>::max())));
    frameCallback.reset(wl_surface_frame(surface.get()));
    static constexpr wl_callback_listener next = {[](void* data, wl_callback*, std::uint32_t) { static_cast<Impl*>(data)->frameCallback.reset(); }};
    wl_callback_add_listener(frameCallback.get(), &next, this);
    dirty = false;
    return swapchain->Show(*canvas, error);
}

//@own: nothing shown yet
WaylandPopup::WaylandPopup(std::shared_ptr<GpuDevice> gpu, const Globals& globals, std::function<void()> dismissed) : impl_(std::make_unique<Impl>()) {
    impl_->gpu = std::move(gpu), impl_->globals = globals, impl_->dismissed = std::move(dismissed);
}
//@own: with its surface
WaylandPopup::~WaylandPopup() { impl_->Destroy(); }

//@own: made on first use
WindowRenderer* WaylandPopup::Renderer(std::string* error) {
    if (!impl_->renderer) impl_->renderer = WindowRenderer::Create(impl_->gpu, error);
    return impl_->renderer.get();
}

//@own: the picture drawn at its size, and the surface made or asked to go elsewhere; it is shown at a later Step
bool WaylandPopup::Show(PopupRequest request, const Parent& parent, double scale, std::optional<std::uint32_t> grab, bool takesPointer, std::string* error) {
    Timing::Scope timing("popup.show");
    Impl& impl = *impl_;
    if (Renderer(error) == nullptr) return false;
    if (impl.fading) Hide();
    impl.scale = scale, impl.takesPointer = takesPointer;
    impl.bodyWidth = std::max(static_cast<int>(std::lround(request.frame.width * scale)), 1), impl.bodyHeight = std::max(static_cast<int>(std::lround(request.frame.height * scale)), 1);
    if (!impl.renderer->Resize(impl.bodyWidth, impl.bodyHeight, error)) return false;
    impl.renderer->SetDeviceScale(scale);
    // The window's corner mask at another radius: the same curve at another scale.
    if (const double at = scale * request.cornerRadius / Window::CornerRadius; impl.cornerScale != at) {
        impl.corner = at > 0.0 ? Material::CornerMaskImage(at) : Image{};
        impl.renderer->SetCorner(at > 0.0 ? &impl.corner : nullptr, at > 0.0 ? (impl.corner.width - 1) / 2 : 0);
        impl.cornerScale = at;
    }
    const Margins& m = request.shadow.marginPx;
    const Image& shadow = request.shadow.shadow;
    if (shadow.width <= 0) impl.shadow = {};
    else if (impl.shadow.width != shadow.width || impl.shadow.height != shadow.height || impl.shadow.rgba != shadow.rgba) {
        Window::NinePatch patch;
        if (!Window::MakeShadowPatch(shadow, &patch, error) ||
            !impl.renderer->SetShadow(0, patch, {static_cast<int>(m.left), static_cast<int>(m.top), static_cast<int>(m.right), static_cast<int>(m.bottom)}, error))
            return false;
        impl.shadow = shadow;
    }
    if (impl.shadow.width <= 0) request.shadow.marginPx = {};
    impl.pivot = request.pivot, impl.by = std::max(request.scale, 0.001), impl.opacity = request.opacity;
    const Rect before = impl.place.outer;
    impl.place = impl.PlaceOf(request);
    impl.request = std::move(request);
    if (!impl.Draw(error)) return Hide(), false;
    const Rect& now = impl.place.outer;
    const bool moved = before.x != now.x || before.y != now.y || before.width != now.width || before.height != now.height;
    if (impl.popup && impl.parent.shell == parent.shell) {
        if (!moved) return true;
        if (xdg_popup_get_version(impl.popup.get()) >= XDG_POPUP_REPOSITION_SINCE_VERSION) {
            impl.parent = parent, impl.configured = false;
            xdg_popup_reposition(impl.popup.get(), impl.Positioner().get(), 0);
            return true;
        }
    }
    impl.Destroy();
    impl.parent = parent;
    if (!impl.MakeSurface(grab, error)) return Hide(), false;
    return true;
}

//@own: see the header
bool WaylandPopup::Update(std::string* error) { return impl_->Draw(error); }

//@own: what the next picture is shown by
void WaylandPopup::SetEffect(Point pivot, double scale, double opacity) {
    impl_->pivot = pivot, impl_->by = std::max(scale, 0.001), impl_->opacity = opacity;
    impl_->dirty = true;
}

//@own: a fade begun, for one that is on the screen
void WaylandPopup::Fade(double seconds, double now) {
    Impl& impl = *impl_;
    if (!impl.request || !impl.configured || !impl.alpha || seconds <= 0.0) return Hide();
    impl.fadeStart = now, impl.fadeSeconds = seconds;
    impl.fading = impl.dirty = true, impl.takesPointer = false;
}

//@own: gone at once
void WaylandPopup::Hide() {
    impl_->request.reset();
    impl_->fading = false;
    impl_->Destroy();
}

// NSAnimationContext's default timing is taken for the fade (seam MenuFadeCurve): a cosine's ease in and out.
//@own: see the header
bool WaylandPopup::Step(double now, std::string* error) {
    Impl& impl = *impl_;
    if (!Ready()) return true;
    if (impl.fading) {
        const double t = std::clamp((now - impl.fadeStart) / impl.fadeSeconds, 0.0, 1.0);
        if (t >= 1.0) return Hide(), true;
        impl.opacity = 0.5 + 0.5 * std::cos(t * 3.14159265358979323846);
        impl.by = 1.0;
        if (!impl.Present(error)) return false;
        impl.dirty = true;
        return true;
    }
    return impl.Present(error);
}

//@own: a fade ends on its time even when nobody asks for its pictures
bool WaylandPopup::Ready() const {
    const Impl& impl = *impl_;
    return impl.popup && impl.configured && impl.dirty && (!impl.frameCallback || (impl.fading && Now() >= impl.fadeStart + impl.fadeSeconds));
}

//@own: accessor
bool WaylandPopup::Awaits() const { return impl_->popup && (!impl_->configured || impl_->frameCallback); }
//@own: accessor; one that fades is over for its owner
bool WaylandPopup::Open() const { return impl_->request.has_value() && !impl_->fading; }
//@own: accessor
bool WaylandPopup::Fading() const { return impl_->fading; }
//@own: accessor
bool WaylandPopup::Grabs() const { return impl_->grabs; }
//@own: accessor
bool WaylandPopup::Owns(const wl_surface* surface) const { return surface != nullptr && impl_->surface.get() == surface; }
//@own: see the header
Point WaylandPopup::ToBody(Point local) const {
    const Impl::Place& at = impl_->place;
    return {local.x - at.left + at.outer.x, local.y - at.top + at.outer.y};
}
//@own: accessor
Rect WaylandPopup::Frame() const { return impl_->request ? impl_->request->frame : Rect{}; }
//@own: accessor
Point WaylandPopup::Shift() const { return impl_->shift; }
//@own: see the header
WaylandPopup::Parent WaylandPopup::AsParent() const { return {impl_->shell.get(), impl_->place.outer, impl_->shift, true}; }

} // namespace Glassier::Platform
