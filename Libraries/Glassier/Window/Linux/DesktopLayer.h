#pragma once

// Where a surface over the desktop can be: Wayland tells a program neither its monitor nor what the panels leave of it before it has a window
// there, so a surface that shows nothing goes first and is asked. All calls from the host's thread.
#include <Glassier/Types.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

struct wl_buffer;
struct wl_compositor;
struct wl_display;
struct wl_output;
struct wl_shm;
struct wp_fractional_scale_manager_v1;
struct wp_viewporter;
struct xdg_wm_base;
struct zwlr_layer_shell_v1;

namespace Glassier::Platform {

struct LayerGlobals {
    wl_display* display = nullptr;
    wl_compositor* compositor = nullptr;
    wl_shm* shm = nullptr;
    wp_viewporter* viewporter = nullptr;
    wp_fractional_scale_manager_v1* scales = nullptr;   // null: whole scales only
    xdg_wm_base* shell = nullptr;
    zwlr_layer_shell_v1* layers = nullptr;
};

struct DesktopPlace {
    wl_output* output = nullptr;
    Size workArea;                  // points
    Point workAt;                   // its corner from the monitor's
    std::uint32_t scale120 = 120;   // 120ths
};

// On `output`, or on the one the compositor would put a new window on. False with *error when the connection fails or nothing answers.
bool FindDesktopPlace(const LayerGlobals& globals, wl_output* output, DesktopPlace* place, std::string* error);

// One clear pixel, for a surface that is there and shows nothing; null when the system gives no memory. The caller destroys it.
wl_buffer* ClearPixel(wl_shm* shm);

} // namespace Glassier::Platform
