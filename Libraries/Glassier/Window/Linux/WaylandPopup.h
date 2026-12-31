#pragma once

// A popup over a window: a surface of its own (xdg_popup), its shadow in margins outside its geometry as the window's is. The compositor keeps it
// on the screen, so it may come elsewhere than it was asked for: Shift says how far, and everything else is told in the points it was asked in.
// What is shown waits for the compositor's configure, and each picture for the one before. All calls from the host's thread.
#include <Glassier/Render/GpuSurface.h>
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Window/WindowRenderer.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

struct wl_compositor;
struct wl_display;
struct wl_seat;
struct wl_surface;
struct wp_alpha_modifier_v1;
struct wp_viewporter;
struct xdg_surface;
struct xdg_wm_base;

namespace Glassier::Platform {

class WaylandPopup {
public:
    struct Globals {
        wl_display* display = nullptr;
        wl_compositor* compositor = nullptr;
        xdg_wm_base* shell = nullptr;
        wp_viewporter* viewporter = nullptr;
        wp_alpha_modifier_v1* alphas = nullptr;   // null: the compositor fades no surface
        wl_seat* seat = nullptr;
    };
    // What it is placed over: the window, or the popup it comes out of.
    struct Parent {
        xdg_surface* shell = nullptr;
        Rect geometry{};   // in whole body points
        Point shift{};
        bool popup = false;
    };
    // `dismissed` is told that the compositor ended it, inside the reading of an event.
    WaylandPopup(std::shared_ptr<GpuDevice> gpu, const Globals& globals, std::function<void()> dismissed);
    ~WaylandPopup();
    WaylandPopup(const WaylandPopup&) = delete;
    WaylandPopup& operator=(const WaylandPopup&) = delete;

    WindowRenderer* Renderer(std::string* error);
    // Shown over `parent`, or an open one given another frame. With `grab`, the serial of the press or the key it answers, a press outside the
    // program ends it. The pointer goes through one that does not take it.
    bool Show(PopupRequest request, const Parent& parent, double scale, std::optional<std::uint32_t> grab, bool takesPointer, std::string* error);
    // Its layers drawn again.
    bool Update(std::string* error);
    void SetEffect(Point pivot, double scale, double opacity);
    // Gone, over `seconds` of the machine's clock from `now`.
    void Fade(double seconds, double now);
    void Hide();

    // A picture handed to the compositor when there is one to hand and it wants it, and the fade taken to `now`.
    bool Step(double now, std::string* error);
    // Whether Step has something to do at once.
    bool Ready() const;
    // Whether the compositor has not asked for the picture after the last.
    bool Awaits() const;
    bool Open() const;
    bool Fading() const;
    bool Grabs() const;

    bool Owns(const wl_surface* surface) const;
    // A point of its surface in body points, as it was asked for.
    Point ToBody(Point local) const;
    // Its frame, and how far the compositor put it from there.
    Rect Frame() const;
    Point Shift() const;
    Parent AsParent() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
