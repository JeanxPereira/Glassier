#include "DesktopLayer.h"
#include "LayerShell.h"
#include "WaylandHandle.h"

#include <chrono>
#include <cstring>
#include <optional>

#include <fractional-scale-v1-client-protocol.h>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <viewporter-client-protocol.h>
#include <wayland-client.h>
#include <xdg-shell-client-protocol.h>

namespace Glassier::Platform {

namespace {

constexpr double kPatience = 0.5;   // seconds for what a compositor may never tell
constexpr int kFar = 100000;        // points: past any monitor

//@own: the steady clock in seconds
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Probe {
    int width = 0, height = 0;
    bool configured = false, closed = false;
    wl_output* entered = nullptr;
    std::uint32_t scale120 = 0;
    int whole = 1;   // the scale of one that knows no fractions
    std::optional<std::pair<int, int>> popup;
};

} // namespace

//@own: one clear pixel
wl_buffer* ClearPixel(wl_shm* shm) {
    const int file = memfd_create("glassier-pixel", MFD_CLOEXEC);
    if (file < 0) return nullptr;
    wl_buffer* buffer = nullptr;
    if (ftruncate(file, 4) == 0) {
        const Owned<wl_shm_pool, wl_shm_pool_destroy> pool(wl_shm_create_pool(shm, file, 4));
        buffer = wl_shm_pool_create_buffer(pool.get(), 0, 1, 1, 4, WL_SHM_FORMAT_ARGB8888);
    }
    close(file);
    return buffer;
}

// The monitor and the scale are told once the surface shows, which it does with one clear pixel that takes no input. Where the area begins is
// told by a popup asked for far past the monitor's corner, which the compositor brings back to it.
//@own: a surface as large as what the panels leave, and what it learns
bool FindDesktopPlace(const LayerGlobals& globals, wl_output* output, DesktopPlace* place, std::string* error) {
    Probe probe;
    const Owned<wl_surface, wl_surface_destroy> surface(wl_compositor_create_surface(globals.compositor));
    static constexpr wl_surface_listener places = {
        [](void* data, wl_surface*, wl_output* on) { static_cast<Probe*>(data)->entered = on; },
        [](void*, wl_surface*, wl_output*) {},
        [](void* data, wl_surface*, std::int32_t scale) { static_cast<Probe*>(data)->whole = scale; },
        [](void*, wl_surface*, std::uint32_t) {},
    };
    wl_surface_add_listener(surface.get(), &places, &probe);
    const Owned<wp_viewport, wp_viewport_destroy> viewport(wp_viewporter_get_viewport(globals.viewporter, surface.get()));
    Owned<wp_fractional_scale_v1, wp_fractional_scale_v1_destroy> fractional;
    if (globals.scales != nullptr) {
        fractional.reset(wp_fractional_scale_manager_v1_get_fractional_scale(globals.scales, surface.get()));
        static constexpr wp_fractional_scale_v1_listener preferred = {[](void* data, wp_fractional_scale_v1*, std::uint32_t scale) { static_cast<Probe*>(data)->scale120 = scale; }};
        wp_fractional_scale_v1_add_listener(fractional.get(), &preferred, &probe);
    }
    const Owned<zwlr_layer_surface_v1, zwlr_layer_surface_v1_destroy> layer(
        zwlr_layer_shell_v1_get_layer_surface(globals.layers, surface.get(), output, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, "glassier-place"));
    static constexpr zwlr_layer_surface_v1_listener told = {
        [](void* data, zwlr_layer_surface_v1* of, std::uint32_t serial, std::uint32_t width, std::uint32_t height) {
            zwlr_layer_surface_v1_ack_configure(of, serial);
            auto& to = *static_cast<Probe*>(data);
            to.width = static_cast<int>(width), to.height = static_cast<int>(height), to.configured = true;
        },
        [](void* data, zwlr_layer_surface_v1*) { static_cast<Probe*>(data)->closed = true; },
    };
    zwlr_layer_surface_v1_add_listener(layer.get(), &told, &probe);
    zwlr_layer_surface_v1_set_anchor(layer.get(), ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM | ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT | ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
    const Owned<wl_region, wl_region_destroy> nothing(wl_compositor_create_region(globals.compositor));
    wl_surface_set_input_region(surface.get(), nothing.get());
    wl_surface_commit(surface.get());

    // The other events of the connection are answered meanwhile.
    const double until = Now() + kPatience;
    const auto wait = [&](const auto& done) {
        while (!done() && !probe.closed) {
            if (wl_display_prepare_read(globals.display) != 0) {
                if (wl_display_dispatch_pending(globals.display) < 0) return false;
                continue;
            }
            wl_display_flush(globals.display);
            pollfd file{wl_display_get_fd(globals.display), POLLIN, 0};
            const double left = until - Now();
            if (left <= 0.0) return wl_display_cancel_read(globals.display), false;
            if (poll(&file, 1, static_cast<int>(left * 1000.0) + 1) > 0) wl_display_read_events(globals.display);
            else wl_display_cancel_read(globals.display);
            if (wl_display_dispatch_pending(globals.display) < 0) return false;
        }
        return !probe.closed;
    };
    if (!wait([&] { return probe.configured; }) || probe.width <= 0 || probe.height <= 0) {
        if (error != nullptr) *error = "the compositor gives a layer over the desktop no place";
        return false;
    }
    const Owned<wl_buffer, wl_buffer_destroy> pixel(ClearPixel(globals.shm));
    if (pixel) {
        wp_viewport_set_destination(viewport.get(), probe.width, probe.height);
        wl_surface_attach(surface.get(), pixel.get(), 0, 0);
        wl_surface_damage_buffer(surface.get(), 0, 0, 1, 1);
        wl_surface_commit(surface.get());
    }
    const Owned<xdg_positioner, xdg_positioner_destroy> positioner(xdg_wm_base_create_positioner(globals.shell));
    xdg_positioner_set_size(positioner.get(), 1, 1);
    xdg_positioner_set_anchor_rect(positioner.get(), 0, 0, 1, 1);
    xdg_positioner_set_anchor(positioner.get(), XDG_POSITIONER_ANCHOR_TOP_LEFT);
    xdg_positioner_set_gravity(positioner.get(), XDG_POSITIONER_GRAVITY_BOTTOM_RIGHT);
    xdg_positioner_set_offset(positioner.get(), -kFar, -kFar);
    xdg_positioner_set_constraint_adjustment(positioner.get(), XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_X | XDG_POSITIONER_CONSTRAINT_ADJUSTMENT_SLIDE_Y);
    const Owned<wl_surface, wl_surface_destroy> cornerSurface(wl_compositor_create_surface(globals.compositor));
    const Owned<xdg_surface, xdg_surface_destroy> cornerShell(xdg_wm_base_get_xdg_surface(globals.shell, cornerSurface.get()));
    static constexpr xdg_surface_listener acknowledges = {[](void*, xdg_surface* of, std::uint32_t serial) { xdg_surface_ack_configure(of, serial); }};
    xdg_surface_add_listener(cornerShell.get(), &acknowledges, &probe);
    const Owned<xdg_popup, xdg_popup_destroy> corner(xdg_surface_get_popup(cornerShell.get(), nullptr, positioner.get()));
    static constexpr xdg_popup_listener corners = {
        [](void* data, xdg_popup*, std::int32_t x, std::int32_t y, std::int32_t, std::int32_t) { static_cast<Probe*>(data)->popup.emplace(x, y); },
        [](void*, xdg_popup*) {},
        [](void*, xdg_popup*, std::uint32_t) {},
    };
    xdg_popup_add_listener(corner.get(), &corners, &probe);
    zwlr_layer_surface_v1_get_popup(layer.get(), corner.get());
    wl_surface_commit(cornerSurface.get());
    wait([&] { return probe.entered != nullptr && probe.popup && (globals.scales == nullptr || probe.scale120 != 0); });
    place->output = output != nullptr ? output : probe.entered;
    place->workArea = {static_cast<double>(probe.width), static_cast<double>(probe.height)};
    // One that keeps no popup on the monitor leaves it far away: the area is taken to begin at the corner then.
    const bool kept = probe.popup && probe.popup->first > -kFar / 2 && probe.popup->second > -kFar / 2;
    place->workAt = kept ? Point{static_cast<double>(-probe.popup->first), static_cast<double>(-probe.popup->second)} : Point{};
    place->scale120 = probe.scale120 != 0 ? probe.scale120 : static_cast<std::uint32_t>(probe.whole) * 120;
    return true;
}

} // namespace Glassier::Platform
