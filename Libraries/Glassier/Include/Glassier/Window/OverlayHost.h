#pragma once

#include <Glassier/Window/WindowHost.h>
#include <Glassier/Window/WindowRenderer.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Types.h>

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Glassier::Platform {

// One frame of an overlay: its size in points, and the desktop behind it as a texture of size * scale pixels, opaque.
struct OverlayFrame {
    Size size;
    double scale = 1.0;
    double timeSeconds = 0.0;
    Rect display;   // the whole monitor, and where the mouse is, over the overlay or not: both in the overlay's points
    Point mouse;
    Render::Texture* behind = nullptr;
    int behindWidth = 0, behindHeight = 0;
    std::vector<Render::Bounds> behindChanges;   // where it changed since the last frame, in the texture's pixels

    bool blind = false;   // there is no picture of the desktop (OverlayHost::Options::needsDesktop)
    bool behindWhole = false;   // all of it is as the desktop was last; else what is past the part that shows may be older (OverlayCallbacks::keeps)

    // The desktop's picture on a layer of the frame's size, marked where it changed: for one that covers the desktop with it.
    void ShowBehind(Render::Layer& desktop) const {
        if (behindChanges.empty()) return;
        const bool whole = behindChanges[0].w >= behindWidth && behindChanges[0].h >= behindHeight;
        desktop.SetContents(behind, behindWidth, behindHeight, whole ? std::span<const Render::Bounds>() : std::span<const Render::Bounds>(behindChanges));
    }
};

// A part of the overlay that takes the pointer, in its points.
struct OverlayShape {
    Rect frame;
    double corner = 0.0;
};

// Keys held together that the system tells a program of while another has the focus: a letter, a digit or a space with at least one modifier.
struct Shortcut {
    Runtime::KeyModifiers modifiers;
    char key = ' ';
};

struct OverlayCallbacks {
    // The layers of the overlay's renderer brought to the frame, which are over the desktop: only what is to be drawn of its picture is the caller's to place.
    std::function<bool(WindowRenderer&, const OverlayFrame&, std::string* error)> layers;
    // A frame was not drawn, and why: the overlay still shows the one before (HostCallbacks::frameLost).
    std::function<void(const std::string& why)> frameLost;
    // Whether the caller's own content still moves; without it a frame is drawn when the desktop behind changed or one was asked for.
    std::function<bool()> moving;
    // Whether the next frame is to have the desktop as it was last, whole (OverlayFrame::behindWhole), and not a newer picture: what the
    // caller keeps of it is about to go.
    std::function<bool()> keeps;
    // At rest nothing runs until an input, a request or a change behind: in how many seconds `moving` is asked again all the same, never
    // without a value. Without the callback, ten times a second.
    std::function<std::optional<double>()> wake;
    // Pointer events in the overlay's points; a press keeps the pointer until it ends.
    std::function<void(const PointerEvent&)> pointer;
    std::function<bool(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers)> key;
    // A modifier key went down or up while the overlay has the keyboard, and those held now. With it the keys pressed with Option come to `key`
    // too instead of the system's menus.
    std::function<void(Runtime::KeyModifiers held)> modifiers;
    // Text typed (UTF-8), the wheel, and whether the pointer there is over text to edit. An input method's composition is the system's own
    // window (seam OverlayComposition), and a precision touchpad's pan comes as a precise wheel.
    std::function<void(const std::string& utf8)> text;
    std::function<void(const ScrollEvent&)> scroll;
    std::function<Runtime::TouchTarget(Point position)> touch;   // as HostCallbacks has them
    std::function<void(const Runtime::TransformEvent&)> transform;
    std::function<bool(Point position)> overText;
    // The pointer's shape at a point, asked before overText: a resize along the vertical or horizontal, or none to fall back to it.
    enum class Cursor { Default, ResizeUpDown, ResizeLeftRight };
    std::function<Cursor(Point position)> cursor;
    // Files dragged from another program over the overlay (their paths, UTF-8, in the overlay's points): entering, moving, leaving and the
    // drop. True takes them (a link is offered); without the callback the overlay takes no drags.
    using DropPhase = Platform::DropPhase;
    std::function<bool(DropPhase phase, Point position, const std::vector<std::string>& files, Runtime::KeyModifiers held)> drop;
    // The overlay has the activation from now on, or not any more; before `deactivated`.
    std::function<void(bool active)> activation;
    // Another window took the activation: a press outside, Alt+Tab; or a press came to one that takes none (OverlayHost::PressedOutside).
    std::function<void()> deactivated;
    // The overlay's shortcut was pressed, or another process asked for it (OverlayHost::Summon); `waiting`: it was hidden and comes now.
    std::function<void(bool waiting)> summoned;
    // The same by a process that wants something of it (Summon's `what`, not 0), instead of `summoned`; without the callback, `summoned`.
    std::function<void(bool waiting, int what)> asked;
    // What was made on the renderer's context is given back now.
    std::function<void()> released;
    // An overlay that stays is over by itself, for a frame that failed or because it was dismissed; it is let go of between two events.
    std::function<void(const std::string& why)> ended;
};

// A window over the desktop for a surface of the system (Control Center, Spotlight): above every other, without a frame, a shadow or a
// taskbar button, seen through where its layers are not opaque. Its glass bends a picture of what lies behind it, the overlays below it with
// it (WindowRenderer::SetUnder), as the window server hands a backdrop the layers under its window. The desktop is followed live, a
// refresh or two late; with `live` false it is the picture of the moment it came. Captures (screenshots, recordings, remote access) see the
// window, but for a live one on a Windows that cannot leave a window out of one capture alone (ScreenCapture::LeavesOut).
//
// On Linux it is a layer over the desktop (wlr-layer-shell), and no program can leave its own out of a picture of the monitor: what lies behind a
// part is what was there when that part came to show, live or not (seam OverlayLive). A shortcut of its own is the desktop's to give: the
// program started again summons the one that waits (seam OverlayShortcut), and the Control key tapped twice is not seen.
// One that takes the focus and hears of losing it takes every press on its frame, and one beside what it shows is its end, not the window's
// under it (seam OverlayPressOutside).
class OverlayHost {
public:
    static constexpr double kReach = 128.0;
    struct Options {
        // The overlay's frame in points, from the work area of the monitor the pointer is on, (0, 0) its top-left corner, and that monitor.
        std::function<Rect(Size workArea, const Rect& display)> place;
        // What of the frame shows and takes the pointer, in its own points, at first; all of it without one.
        std::function<Rect(Size workArea, const Rect& display)> shows;
        bool live = true;
        bool activates = true;   // false for a check that must not take the focus
        // Where the system gives no picture of the desktop the overlay fails, or with false it comes all the same, without one: nothing is behind
        // its glass then (OverlayFrame::blind).
        bool needsDesktop = true;
        // The height along the monitor's top edge that the system keeps the other windows out of while the overlay is there (an app bar). Such an
        // overlay goes out of sight while a program covers its monitor whole, and is placed again when the monitor changes.
        double reserves = 0.0;
        // With one the overlay stays: Run starts hidden, the shortcut brings it, on the monitor the pointer is on by then, and Close hides it
        // again. Only Dismiss ends Run.
        std::optional<Shortcut> shortcut;
        // The Control key tapped twice with nothing between brings an overlay that stays too (Runtime::DoubleTap).
        bool controlTwice = false;
        // The overlay stays without a shortcut of its own: it waits hidden until Bring, and Close hides it again. Whatever loop the thread
        // runs serves it, and Run is not called.
        bool stays = false;
        std::wstring name = L"Glassier";   // the window's, what Summon and Dismiss find it by
    };
    static std::unique_ptr<OverlayHost> Create(Options options, OverlayCallbacks callbacks, std::string* error);
    ~OverlayHost();
    OverlayHost(const OverlayHost&) = delete;
    OverlayHost& operator=(const OverlayHost&) = delete;

    void RequestFrame();   // from any thread
    // The desktop followed or kept as it is now (Options::live), from any thread.
    void SetLive(bool live);
    Point Mouse() const;   // where the mouse is now, over the overlay or not, in the overlay's points
    // Another part of the frame shows from now on; what is past it belongs to the windows below. Nothing without one.
    // `reach`: how far past it, in points, the desktop still counts in what it draws (a glass's blur and refraction): a change farther out makes
    // no frame.
    void Show(std::optional<Rect> part, double reach = kReach);
    // What of the part that shows takes the pointer from now on, so that a shadow and the room around a shape leave it to what is below; a drag
    // that began in one keeps it. All of the part without shapes.
    void Take(std::optional<std::vector<OverlayShape>> shapes);
#ifdef _WIN32
    // What shows is scaled about `pivot`, in points, faded, and blurred by a radius, as the window server transforms a window. From the layers'
    // callback, for its frame on.
    void SetEffect(Point pivot, double scaleX, double scaleY, double opacity, double blurRadius);
#endif
    // Ends Run, or hides the overlay when it stays.
    void Close();
    // An overlay that stays placed and shown; nothing more than a frame when it is there already. `beside`: what it was asked from, in pixels
    // of the virtual screen, on whose monitor it comes; without one it is the monitor the pointer is on. On the overlay's thread.
    void Bring(std::optional<Rect> beside = std::nullopt);
    // That rectangle in the overlay's points; on Linux none, for no program knows where it is on the screen.
    std::optional<Rect> Beside() const;
    // The keyboard to the overlay from now on, though it was made not to activate (a field in it took the focus).
    void TakeFocus();
    // The end of that: not to activate again, and the window that was in front before back there; without `front` the front is left for what was
    // just opened to take.
    void GiveFocusBack(bool front = true);
    // An overlay that stays, in any process, brought as its shortcut does, or ended; false when there is none of that name.
    static bool Summon(const std::wstring& name, int what = 0);
    static bool Dismiss(const std::wstring& name);
    // The same as another window taking the activation, for a press on one that takes none.
    static bool PressedOutside(const std::wstring& name);
    // Shows the window with its first frame in it, at once or when it is asked for, and pumps messages until its end; 0, or 1 with *error when a frame failed.
    int Run(std::string* error);

private:
    OverlayHost();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
