#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <Glassier/Window/Compositor.h>
#include <Glassier/Window/WindowRenderer.h>
#include <Glassier/Runtime/Accessibility.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/Touch.h>
#include <Glassier/Types.h>
#include <Glassier/Window/Tiling.h>
#include <Glassier/Window/Metrics.h>
#include <Glassier/Window/WindowState.h>
#include <Glassier/Window/WindowTransform.h>

namespace Glassier::Platform {

// Everything a frame needs from the caller. Sizes are device pixels, scale is device pixels per point.
struct FrameRequest {
    int bodyWidthPx, bodyHeightPx;
    double scale;
    bool active;
    double timeSeconds;
    // The window is in full screen: square corners, no shadow, no title bar in the window (Window::FrameInput::fullScreen).
    bool fullScreen = false;
    // In full screen, whether the title bar is shown over the window's top (Window::FullScreenTitleBarShown).
    bool titleBarShown = false;
};

// The shadow and the rim around a body, in an image of the body plus `marginPx`; empty when there is none.
struct ShadowImage {
    Image shadow;
    Margins marginPx;
    // The inner rim drawn over the window (the Shadow layer's border): its alpha, width in points and colour; no rim at width 0.
    double borderAlpha = 0.0, borderWidthPt = 0.0;
    bool borderWhite = false;
};

struct PointerEvent {
    enum class Type { Move, Down, Up, Leave, Cancel } type;
    Point position; // body points, origin at the body's top-left
    int button;     // 0 left, 1 right, 2 middle
    int clicks = 1; // a press: 1, 2 for the second of a double click, and so on (the system's time and distance)
    Runtime::KeyModifiers modifiers = {};
    bool touch = false;   // a finger's on the screen (Runtime/Touch.h)
};

// The phase a control is told for a host's event. A move stays a Move: Runtime::InputRouter makes it a Drag for the control whose press
// lasts.
inline Runtime::PointerPhase PhaseOf(PointerEvent::Type type) {
    using Type = PointerEvent::Type;
    using Phase = Runtime::PointerPhase;
    return type == Type::Down ? Phase::Down : type == Type::Up ? Phase::Up : type == Type::Leave ? Phase::Leave : type == Type::Cancel ? Phase::Cancel : Phase::Move;
}

// Whether the event is a press or a release of a button other than the left one.
inline bool OtherButton(const PointerEvent& event) {
    return event.button != 0 && (event.type == PointerEvent::Type::Down || event.type == PointerEvent::Type::Up);
}

// The phases of a surface that routes its own events: a move while the left button is held is a Drag, until a release or a cancel.
struct PressPhases {
    bool down = false;
    Runtime::PointerPhase Of(const PointerEvent& event) {
        using Type = PointerEvent::Type;
        if (event.type == Type::Down && event.button == 0) down = true;
        const Runtime::PointerPhase phase = event.type == Type::Move && down ? Runtime::PointerPhase::Drag : PhaseOf(event.type);
        if (event.type == Type::Up || event.type == Type::Cancel) down = false;
        return phase;
    }
};

// A wheel message (WM_MOUSEWHEEL): where the pointer is, in body points, and the turn in lines (positive: away from the user, the
// content moves down). A precise delta (not a whole number of the wheel's 120 units, a precision touchpad's) is flagged: it is the
// one that may stretch a scroll view (Components\ScrollPhysics.h, seams WheelLines and PreciseWheel).
// A precision touchpad's pan from Direct Manipulation (Platform\TouchpadInput.h) has a phase and points, `lines` and `precise` unset; the wheel's
// events have no phase. A touchpad's pinch comes as wheel events with Control.
using ScrollPhase = Runtime::ScrollPhase;
using ScrollEvent = Runtime::ScrollEvent;

// Files dragged from another program over a window: entering, moving, leaving and the drop.
using DropPhase = Runtime::DropPhase;

// Which way the divider of two columns, or of two views one over the other, can go from where it is.
using ColumnResize = Runtime::ResizeCursor;

struct HostCallbacks {
    // The reference of the shadow pieces: a square body of any size that holds them, whose shadow, rim and margins depend on the appearance,
    // the active state and the scale only. Asked again only when the scale or the theme changes.
    std::function<ShadowImage(const FrameRequest&)> shadow;
    // The body, drawn on the render tree: the app brings the layers of the host's renderer to the request's state, once per frame before the
    // draw; false and *error, or an exception, and the frame is not drawn (frameLost). The destination is the body's size and keeps its pixels; the bounds of each frame's damage are
    // handed to the compositor.
    std::function<bool(const FrameRequest&, WindowRenderer&, std::string* error)> layers;
    // A frame was not drawn, and why: the window still shows the one before, and the next asked for draws it whole. Told once for the same
    // reason in a row. A window whose first frame fails, or whose graphics device is gone, ends its run with the exit code 1 instead.
    std::function<void(const std::string& why)> frameLost;
    // The host is about to let go of the renderer `layers` was given: whatever the app made on its context (contents, layers) goes now.
    std::function<void()> layersReleased;
    std::function<void(const PointerEvent&)> pointer;
    // In full screen with the title bar up, where the title bar's buttons are out of reach: the pointer's events for the content
    // alone. Without it they are dropped.
    std::function<void(const PointerEvent&)> contentPointer;
    // A wheel turn over the body, on the thread of Run. Empty ignores the wheel.
    std::function<void(const ScrollEvent&)> scroll;
    // What there is for a finger on the screen at a body point; without it a finger is a press alone. And two fingers, where that says a view
    // has a gesture for them.
    std::function<Runtime::TouchTarget(Point position)> touch;
    std::function<void(const Runtime::TransformEvent&)> transform;
    std::function<void(bool active)> activation;
    std::function<void(Size bodyPoints, double scale)> resized;
    std::function<void()> themeChanged;
    // The Option key's stand-in is Alt: called with its state when it changes while the window has the keyboard focus, and with false when the focus is lost.
    std::function<void(bool optionDown)> optionKey;
    // A key the Runtime names (Runtime/Input.h), on the thread of Run; true when it was taken, else the system has it. Command's stand-in is
    // Control. F11 is the window's own.
    std::function<bool(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers)> key;
    // Text typed, dead keys and input methods resolved (UTF-8), and the text an input method composes with its caret in bytes (empty: ended).
    std::function<void(const std::string& utf8)> text;
    std::function<void(const std::string& utf8, std::size_t caret)> composition;
    // The caret's rectangle in body points while text is being edited, where an input method's window goes; none otherwise.
    std::function<std::optional<Rect>()> caret;
    // Whether the pointer at a body point is over text to edit: the I-beam's place.
    std::function<bool(Point position)> overText;
    // The pointer at a body point over the divider of two columns, and which way it can go; none elsewhere.
    std::function<std::optional<ColumnResize>(Point position)> columnResize;
    // Whether the content has a control at a body point: there the title bar does not drag the window, and the pointer is the control's.
    std::function<bool(Point position)> takesPointer;
    // The system's size or move loop began (true) or ended (false); no pointer events reach the window inside it.
    std::function<void(bool live)> liveResize;
    // The window's state notifications, in the order Notes AppKit\WindowStates.md gives, on the thread of Run.
    std::function<void(Window::Notification)> notification;
    // windowShouldClose:, asked by the system's close (the title bar button, Alt+F4, the taskbar) and RequestClose, not by Close. Empty answers yes.
    std::function<bool()> shouldClose;
    // The window is gone, on the thread of Run. The host is still inside the event that ended it: whoever lets go of it here does so with
    // EventLoop::Post.
    std::function<void()> closed;
    // Files dragged over the body (their paths, UTF-8, in its points), on the thread of Run. True takes them (a link is offered); without it
    // the window takes no drags.
    std::function<bool(DropPhase phase, Point position, const std::vector<std::string>& files, Runtime::KeyModifiers held)> drop;
    // The same for drags of any kind, asked first; what it answers None to is `drop`'s.
    std::function<Runtime::DropOperation(DropPhase phase, Point position, const Runtime::Transfer& transfer)> transfer;
    // The elements of the body for a screen reader, asked only once there is one, on the thread of Run; and what runs an action of one of
    // them as an event of the window is run, at once without it. A frame follows an action.
    std::function<std::vector<Runtime::AccessibilityNode>()> accessibility;
    std::function<void(const std::function<void()>& run)> acts;
};

// What the host knows about one frame at the moment it was handed to the compositor, for a verification run. Rectangles are
// screen pixels [left, top, right, bottom].
struct FrameTraceRect {
    int left{}, top{}, right{}, bottom{};
};

struct FrameTrace {
    std::int64_t counter{};          // QueryPerformanceCounter when the frame was handed over
    FrameTraceRect intended;         // the rectangle the window was last asked to have (the zoom step's frame, a SetWindowPos)
    FrameTraceRect main, shadow;     // GetWindowRect of both windows at that moment
    bool shadowVisible{};
    bool active{};                   // the active state the frame was painted for
    int bodyWidthPx{}, bodyHeightPx{};     // the body size the frame was painted for
    int shadowWidthPx{}, shadowHeightPx{}; // the size of the shadow content handed over, 0 when the frame had none
    double workMs{};                       // the frame's own work, without waits for the display
    double commitMs{};                     // the time of the hand-over itself
    double drawMs{}, handOffMs{};          // on the tree: the layers' draw, and the damage converted and copied into the body's piece
    int damagePx{};                        // on the tree: the pixels of the damage's bounds
};

// What the host applied for one frame of a window transform (order-in or order-out), as the compositor holds it after the commit.
// `body` and `shadow` are read back from the compositor: a frame in which they disagree about scale or opacity is a defect.
struct AnimationTrace {
    Window::TransformKind kind{};
    std::uint64_t id{};      // one per animation; a replaced animation and its replacement have different ids
    std::int64_t counter{};  // QueryPerformanceCounter when the frame was handed to the compositor
    double seconds{};        // the animation's own time at this frame: progress times its duration
    double progress{}, spring{}, scale{}, alpha{}, blurRadius{};
    double scaleX{}, scaleY{}; // the scale after the half-pixel snap, as sent to the compositor
    RootEffect body, shadow;
    bool shadowShown{};
    bool first{}, last{};    // the animation's first frame (progress 0) and its last (progress 1)
};

// The two snapshots one full-screen transition put on its overlay: the window before the change and after it, each with the
// shadow's margins in pixels around the body (none when the window had no shadow).
struct SnapshotTrace {
    bool enter{};
    Image before, after;
    Margins beforeMargins, afterMargins;
};

// A borderless per-pixel-alpha window, placed as Notes\Platform\WindowPlacement.md measured it
// (option B): the main window is exactly the body, so Windows' snap, maximize, minimize and the
// system move and size loops act on the body, and a click-through window behind it carries the
// shadow and follows it. The main window's class is "GlassierWindowHostMain", the shadow
// window's "GlassierWindowHostShadow".
//
// Create makes the windows hidden; Run shows them (without activation when the main window carries
// WS_EX_NOACTIVATE) and pumps messages until the main window is closed. Several windows of one thread are
// shown each with Show and run together by an EventLoop (EventLoop.h). RequestFrame and Close may
// be called from any thread; every other member from the thread that called Create.
struct PopupRequest {
    Rect frame;             // in body points; it may leave the body
    // Where the frame may go while the popup is open: its window is this large from the start, and a new frame moves the picture in it,
    // in one step with it. The frame alone by default.
    std::optional<Rect> room = {};
    double cornerRadius = 0.0;   // continuous; 0: no corner, the picture's own alpha is the popup's shape
    // What the popup's window, its shadow with it, is scaled about (a point of the frame) and by, and its opacity, as it comes:
    // SetPopupEffect's values from the first picture on.
    Point pivot{};
    double scale = 1.0, opacity = 1.0;
    bool passes = false;    // no window under the pointer for the system either, and over every other
    ShadowImage shadow;     // a reference frame's shadow with the body cut out of it, in pixels (Window::MakeShadowPatch)
    // The popup's layers brought to its state, over the popup's own renderer, whose tree is the caller's.
    std::function<bool(WindowRenderer&, double scale, std::string* error)> layers;
};

// What goes along under the pointer of a drag out of the window: at `frame` when the pointer was at `pressed`, both in body points.
struct DragPicture {
    Rect frame{};
    Point pressed{};
    // Its layers, over a renderer of their own as a popup's; the renderer keeps them until the next drag's.
    std::function<bool(WindowRenderer&, double scale, std::string* error)> layers;
};

// Where the events go while popups are open.
struct PopupEvents {
    // The keys, what is typed with them and an input method's composition stay the window's own callbacks' (a popover with text fields in it);
    // `key` and `modifiers` are then not called.
    bool windowKeys = false;
    // Every pointer, wheel and key event, the pointer in body points.
    std::function<void(const PointerEvent&)> pointer;
    std::function<void(Point position, double lines)> wheel;
    std::function<void(Runtime::Key key, Runtime::KeyPhase phase)> key;
    // The modifiers held, when they change (Option's stand-in is Alt).
    std::function<void(Runtime::KeyModifiers held)> modifiers;
    // The time asked for with RequestPopupTick.
    std::function<void()> tick;
    // The host ended them: the window lost the activation or the pointer.
    std::function<void()> dismissed;
};

class WindowHost {
public:
    // The window is body-sized in points at the primary monitor's DPI. *error is set on failure. With `gpu`, the windows are
    // composed on that device's D3D11 device (Compositor::Create(gpu)), which the host then holds; without, on one of their own.
    static std::unique_ptr<WindowHost> Create(Size bodyPoints, const HostCallbacks&, std::string* error,
                                              std::shared_ptr<GpuDevice> gpu = nullptr);

    // An animation asks for its next frame from inside the paint callback (or any thread) while it has motion left; requests coalesce and the frame carries FrameRequest::timeSeconds.
    void RequestFrame();
    // A frame `seconds` from now, on the thread of Run; the last call stands.
    void RequestFrameIn(double seconds);
    // `run` called once `seconds` from now, between two messages and not inside a frame, on the thread of Run, from which it is asked for; the
    // last call stands, and an empty one takes it back.
    void CallIn(double seconds, std::function<void()> run);
    // `run` called once between two messages and not inside a frame, on the thread of Run, in the order they are asked for; from any thread.
    void Perform(std::function<void()> run);
    // Whether the platform has popups; without them what would open one is drawn in the window.
    static bool HasPopups();
    // Popups: windows of their own over this one, never activated, each with a shadow in its own margins: a menu and its submenus, by
    // `level` from 0. The pointer is captured from BeginPopups to EndPopups. All from the thread of Run.
    // With `base` above 0 the popups under that level stay, and their events wait until EndPopups(base): a menu over a popover.
    void BeginPopups(PopupEvents events, std::size_t base = 0);
    // Shows a level's popup, or gives an open one another frame.
    bool ShowPopup(std::size_t level, PopupRequest request, std::string* error);
    // A level's layers drawn again.
    bool UpdatePopup(std::size_t level, std::string* error);
    // A shown level's window scaled about a point of its frame and faded (a popover coming and going on its spring).
    bool SetPopupEffect(std::size_t level, Point pivot, double scale, double opacity, std::string* error);
    // The levels from `level` gone, fading over `seconds`.
    void ClosePopups(std::size_t level, double seconds);
    // The events go back to the window.
    void EndPopups(std::size_t base = 0);
    // PopupEvents::tick in `seconds`; the last call stands, and a negative one takes it back.
    void RequestPopupTick(double seconds, std::size_t base = 0);
    // The work area of the window's monitor, in body points; on Linux the monitor with the window in its middle, as nothing says where it is.
    Rect PopupArea() const;
    // A level's renderer, made on first use and let go of after HostCallbacks::layersReleased.
    WindowRenderer* PopupRenderer(std::size_t level, std::string* error);
    // Whether a drag may leave the window.
    static bool HasDrags();
    // A drag out of a press that goes on, for this program's windows and every other's, until it is let go or given up. To be called between
    // two events (Perform). What came of it, and whether it was let go rather than given up; on Linux only a drag that was taken is told from one
    // given up.
    Runtime::DropOperation RunDrag(const Runtime::Transfer& transfer, DragPicture picture, bool* released = nullptr);
    // The body as it was last drawn.
    bool ReadBody(Image& out, std::string* error);
    // What the screen shows now at a frame of body points, opaque: what lies behind a popup that leaves the body.
    bool ReadScreen(const Rect& frame, Image& out, std::string* error) const;
    // Shows the window: Run's first act, for a window among others of an EventLoop.
    void Show();
    // Shows the window and takes the events of its thread until it is closed. Returns 0 after a normal close, 1 when a frame failed to present
    // (the call is named on stderr).
    int Run();
    // The same for a window that is shown already.
    int RunShown();
    // What Run returns, once the window is closed.
    int ExitCode() const;
    // The window down and to the right of another by that many points, back at the top where it would leave the screen. Not on Linux: Wayland
    // places no window.
    void PlaceBeside(const WindowHost& other, double points);
    // Closes at once (close:): no windowShouldClose:, no transition. The window still goes through the state notifications. Any thread.
    void Close();
    // Resizes the main window to a body of whole points, keeping its top-left corner; safe from any
    // thread (the resize runs on the thread of Run).
    void ResizeBody(Size bodyPoints);
    // Makes the body `width` whole points wide over a split view column's 0.25 s, its right edge or its left one held (Components::SplitGrowth);
    // nothing for a window that is minimized, maximized, in full screen or being sized. Any thread. On Linux at once: the compositor holds the edges.
    void GrowBody(double width, bool keepsRight);
    // The name the system shows for the window (the taskbar, the switcher), in UTF-8; from the thread of Create.
    void SetTitle(const std::string& utf8);
    // The window's toolbar, where the traffic lights are hit (Metrics.h); before Run, from its thread.
    void SetTitlebarToolbar(const Window::TitlebarToolbar& toolbar);
    // A window without the resizable style: its edges do not size it and it does not zoom. Before Run, from its thread.
    void SetFixedSize();
    // A window that draws its own corners and shadow, the shadow within `room` points of the body's edges, and is moved by its background: of
    // HostCallbacks `shadow` is not asked, and the window is the body without that room for everyone else. Its size is fixed. Before Run, from
    // its thread. Linux's alone: such a window is an OverlayHost's on Windows.
    void SetOwnFrame(const Margins& room);
    // A window other windows cover whole draws no frames until it is seen again; true draws them all the same, for a program that reads its
    // own picture back. Before Run, from its thread.
    void SetDrawsCovered(bool draws);
    // -[NSWindow center]: in the middle of its monitor's work area across, a quarter of the free height above it, or `across`
    // points to the right of the middle. From its thread.
    void Center(double across = 0.0);
    // Frames fully presented (body and shadow) since Create; safe from any thread.
    std::uint64_t FramesPresented() const;
    // Verification: called on the thread of Run for every frame handed to the compositor. Set before Run.
    void SetFrameTrace(std::function<void(const FrameTrace&)> trace);
    // The close button's action (performClose:): windowShouldClose:, then the close transition, then the window is destroyed. Any thread.
    void RequestClose();
    // miniaturize:, handed to the system's own minimize. Any thread.
    void Minimize();
    // Restores a miniaturized window (deminiaturize:), the system's own restore, and brings the window to the front. Any thread.
    void Restore();
    // -[NSWindow orderWindow:NSWindowBelow relativeTo:]: right behind another window of the process, over everyone else's it is over; the focus
    // stays where it is. Any thread.
    void OrderBelow(const WindowHost& other);
    // One click of the zoom button (Notes AppKitWindowBehavior.md "Zoom"): the window animates to the work area and enters the
    // maximized state with the last frame, or leaves it with the first and animates back to the frame it had; without animation
    // when the system asks for less motion. The shadow window is hidden in the maximized state. May be called from any thread.
    void ToggleZoom();
    bool IsZoomed() const;
    // The zoom animation is on by default; off, a zoom changes the frame at once (as it does when the system asks for less motion).
    void SetZoomAnimated(bool animated);
    // The window put at a position of the zoom button's menu (Window/Tiling.h), with its spring; an arrangement also moves the windows behind
    // it on its monitor, any program's that can be sized. Dragged by its title bar the window takes back the size it had. Any thread. On
    // Linux Fill alone, the maximized state: Wayland places no window.
    void Tile(Window::TilingPosition position);
    // Whether Tile does anything for a position.
    static bool CanTile(Window::TilingPosition position);
    // toggleFullScreen: (Notes AppKit\FullScreen.md): enters full screen, the window filling its monitor with square corners and
    // no shadow, or leaves it, back to the frame (and the maximized state) it had. A Windows window has no space of its own, so the
    // frame is the monitor's rectangle, AppKit's own frame when the space gives no tile rect. Any thread.
    // In full screen the pointer reaches the caller only while the title bar is shown, where its buttons are; it gets a Leave when the
    // bar goes up.
    void ToggleFullScreen();
    bool IsFullScreen() const;
    // Whether a zoom animation is running.
    bool IsAnimating() const;
    // The order-in and order-out transforms are on by default; off, a window is shown and hidden at once (as it is when the system asks for less motion).
    void SetTransformsAnimated(bool animated);
    // Whether an order-in or order-out transform is running.
    bool IsTransforming() const;
    // The state machine's flags, readable from any thread.
    bool IsMiniaturized() const;
    bool IsOrderedIn() const;
    bool IsClosed() const;
    // Verification: called on the thread of Run for every frame of a window transform, after its commit. Set before Run.
    void SetAnimationTrace(std::function<void(const AnimationTrace&)> trace);
    // Verification: called on the thread of Run with both snapshots of every full-screen transition, as it starts. Set before Run.
    void SetSnapshotTrace(std::function<void(const SnapshotTrace&)> trace);
    // The body size in pixels of the last frame flipped.
    Size PresentedBodyPixels() const;
    // Whether the shadow window is shown.
    bool ShadowShown() const;
    Size BodyPoints() const;
    double Scale() const;
    ~WindowHost();

private:
    WindowHost();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
