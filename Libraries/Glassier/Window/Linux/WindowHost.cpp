#include "Accessibility.h"
#include "EventLoop.h"
#include "SwapchainWindow.h"
#include "WaylandDataDevice.h"
#include "WaylandDragIcon.h"
#include "WaylandHandle.h"
#include "WaylandKeyboard.h"
#include "WaylandPointer.h"
#include "WaylandPopup.h"
#include "WaylandTextInput.h"

#include <Glassier/Platform/DesktopPortal.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/GpuSurface.h>
#include <Glassier/Window/WindowHost.h>

#include <Glassier/Material/ContinuousCorner.h>
#include <Glassier/Runtime/Timing.h>
#include <Glassier/Window/Frame.h>
#include <Glassier/Window/FrameKit.h>
#include "Window/FullScreen.h"
#include <Glassier/Window/HitTest.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <mutex>
#include <utility>

#include <alpha-modifier-v1-client-protocol.h>
#include <cursor-shape-v1-client-protocol.h>
#include <fractional-scale-v1-client-protocol.h>
#include <poll.h>
#include <pointer-gestures-unstable-v1-client-protocol.h>
#include <sys/eventfd.h>
#include <text-input-unstable-v3-client-protocol.h>
#include <unistd.h>
#include <viewporter-client-protocol.h>
#include <wayland-client.h>
#include <xdg-decoration-unstable-v1-client-protocol.h>
#include <xdg-shell-client-protocol.h>

// The window as one Wayland surface: the body, and around it the shadow in margins that lie outside the window's geometry
// (xdg_surface.set_window_geometry), so the compositor places and sizes the body alone. A point is a logical pixel; the surface's
// buffer has the compositor's fractional scale and a viewport gives it its logical size.
//
// The compositor decides what Windows leaves to the program: where the window is, whether it is tiled, maximized or in full screen
// (each asked for, and drawn once a configure says so), the animations between them and the window's own coming and going. While it is any
// of the three the body is square and has no shadow, since it touches what is beside it.
namespace Glassier::Platform {

namespace {

constexpr double kDoubleClickSeconds = 0.4, kDoubleClickDistance = 4.0;   // GTK's defaults; no Wayland protocol tells the person's own
constexpr double kDragDistance = 4.0;                                     // how far a press on the title bar moves before the window does
constexpr double kNotchPoints = 15.0;                                     // what a notch of a wheel is on libinput's axis, for a finger's pan over a popup
constexpr double kPopupPatience = 0.1;                                    // how long a popup's step waits for a compositor that asks for no picture
constexpr double kDropPatience = 1.0;                                     // how long a drag out is waited for once its button is up
constexpr int kLargestDispatch = 64 * 65535;                              // the texels a hand-off's one dispatch may have

//@own: the steady clock in seconds, which is the machine's (CACurrentMediaTime)
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

//@own: an error's text, and false
bool Fail(std::string* error, std::string what) {
    if (error != nullptr) *error = std::move(what);
    return false;
}

struct FreeEvent {
    int file = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    ~FreeEvent() { close(file); }
};

//@own: the pointer's shape over a part of the window
wp_cursor_shape_device_v1_shape ShapeOf(Window::Zone zone) {
    using Window::Zone;
    switch (zone) {
    case Zone::Left: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_W_RESIZE;
    case Zone::Right: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_E_RESIZE;
    case Zone::Top: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_N_RESIZE;
    case Zone::Bottom: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_S_RESIZE;
    case Zone::TopLeft: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NW_RESIZE;
    case Zone::TopRight: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NE_RESIZE;
    case Zone::BottomLeft: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SW_RESIZE;
    case Zone::BottomRight: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_SE_RESIZE;
    default: return WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT;
    }
}

//@own: the edge a zone resizes by, none for the others
std::uint32_t EdgeOf(Window::Zone zone) {
    using Window::Zone;
    switch (zone) {
    case Zone::Left: return XDG_TOPLEVEL_RESIZE_EDGE_LEFT;
    case Zone::Right: return XDG_TOPLEVEL_RESIZE_EDGE_RIGHT;
    case Zone::Top: return XDG_TOPLEVEL_RESIZE_EDGE_TOP;
    case Zone::Bottom: return XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM;
    case Zone::TopLeft: return XDG_TOPLEVEL_RESIZE_EDGE_TOP_LEFT;
    case Zone::TopRight: return XDG_TOPLEVEL_RESIZE_EDGE_TOP_RIGHT;
    case Zone::BottomLeft: return XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_LEFT;
    case Zone::BottomRight: return XDG_TOPLEVEL_RESIZE_EDGE_BOTTOM_RIGHT;
    default: return XDG_TOPLEVEL_RESIZE_EDGE_NONE;
    }
}

} // namespace

struct WindowHost::Impl final : LoopSource {
    HostCallbacks callbacks;
    std::shared_ptr<GpuDevice> gpu;

    // Declared in the order they are made, so each goes before what it was made from.
    Owned<wl_display, wl_display_disconnect> display;
    Owned<wl_registry, wl_registry_destroy> registry;
    Owned<wl_compositor, wl_compositor_destroy> compositor;
    Owned<xdg_wm_base, xdg_wm_base_destroy> shell;
    Owned<wp_viewporter, wp_viewporter_destroy> viewporter;
    Owned<wp_fractional_scale_manager_v1, wp_fractional_scale_manager_v1_destroy> scales;
    Owned<zxdg_decoration_manager_v1, zxdg_decoration_manager_v1_destroy> decorations;
    Owned<wp_cursor_shape_manager_v1, wp_cursor_shape_manager_v1_destroy> cursors;
    Owned<zwp_pointer_gestures_v1, zwp_pointer_gestures_v1_destroy> gestures;
    Owned<wl_data_device_manager, wl_data_device_manager_destroy> dataDevices;
    Owned<wp_alpha_modifier_v1, wp_alpha_modifier_v1_destroy> alphas;
    Owned<zwp_text_input_manager_v3, zwp_text_input_manager_v3_destroy> textInputs;
    // The monitors, and the one the window came to last.
    struct Output {
        std::uint32_t name = 0;
        Owned<wl_output, wl_output_destroy> output;
        int width = 0, height = 0;   // pixels, as the desktop is turned
        bool turned = false;
    };
    std::vector<std::unique_ptr<Output>> outputs;
    const wl_output* onOutput = nullptr;
    Owned<wl_seat, wl_seat_destroy> seat;
    Owned<wl_surface, wl_surface_destroy> surface;
    Owned<wp_viewport, wp_viewport_destroy> viewport;
    Owned<wp_fractional_scale_v1, wp_fractional_scale_v1_destroy> fractional;
    Owned<xdg_surface, xdg_surface_destroy> shellSurface;
    Owned<xdg_toplevel, xdg_toplevel_destroy> toplevel;
    Owned<zxdg_toplevel_decoration_v1, zxdg_toplevel_decoration_v1_destroy> decoration;
    std::unique_ptr<WaylandPointer> pointer;
    std::unique_ptr<WaylandKeyboard> keyboard;
    std::unique_ptr<WaylandTextInput> textInput;
    std::unique_ptr<WaylandDataDevice> dataDevice;
    std::unique_ptr<PortalSettingsWatch> settings;
    std::unique_ptr<AccessibilityBridge> accessibility;
    std::unique_ptr<SwapchainWindow> swapchain;
    Owned<wl_callback, wl_callback_destroy> frameCallback;   // while one is awaited, the compositor has not asked for another frame

    // What other threads ask, run on the thread of Run.
    FreeEvent wake;
    std::mutex postedMutex;
    std::vector<std::function<void()>> posted;
    std::atomic<bool> frameWanted{false};

    // What a configure says, whole at xdg_surface.configure.
    struct Configured {
        int width = 0, height = 0;   // 0: the window's own choice
        bool active = false, tiled = false, maximized = false, fullScreen = false, resizing = false;
    };
    Configured coming, now;
    bool configured = false, mapped = false, mustDraw = false;
    bool caretDue = false;              // a frame was drawn: the input method is told of the caret it has, a screen reader of the views
    bool fixedSize = false;             // no edge sizes it (SetFixedSize)
    std::optional<Margins> ownRoom;     // SetOwnFrame
    Size body, floating;                // points; the size it goes back to when the compositor leaves it to the window
    std::uint32_t scale120 = 120;       // the scale in 120ths
    std::atomic<bool> maximizedFlag{false}, fullScreenFlag{false}, orderedInFlag{false}, closedFlag{false};
    std::unique_ptr<Window::WindowStateMachine> states;
    Window::TitlebarToolbar toolbar;
    bool quit = false;
    bool reading = false;   // the connection was prepared to be read
    int exitCode = 0;
    std::atomic<std::uint64_t> framesPresented{0};
    std::atomic<int> presentedWidth{0}, presentedHeight{0};
    std::optional<double> firstFrame, frameAt, backdropAt;
    std::function<void()> callIn;       // CallIn's, until its time
    std::optional<double> callAt;

    // The window's picture, the shadow in its margins, kept from frame to frame.
    std::unique_ptr<WindowRenderer> renderer;
    std::unique_ptr<GpuSurface> canvas;
    int bodyWidth = 0, bodyHeight = 0;   // the renderer's destination
    double cornerScale = -1.0;           // of the corner the renderer has, 0 for none
    struct Shadow {
        double scale = 0.0;              // what it was painted at, 0 for never
        WindowRenderer::ShadowMargins margins;
    };
    std::array<Shadow, 2> shadows;       // by the active state
    int shownState = -2;                 // the state whose shadow and rim are on the canvas, -1 for none

    // The pointer.
    Point at;
    bool inside = false, overContent = false, titleBarShown = false;
    unsigned pressed = 0;   // the buttons held on the content, a bit each
    bool owesWhole = false;  // a frame was lost: the next one is drawn and handed over whole
    std::string lostFrame;   // why the last one was
    bool optionDown = false;
    struct TitlePress {
        Point at;
        std::uint32_t serial = 0;
    };
    std::optional<TitlePress> titlePress;
    int clicks = 1, clickButton = -1;
    double clickTime = 0.0;
    Point clickAt;
    ScrollGesture gesture;
    const wl_surface* over = nullptr;   // the surface the pointer is told of
    std::uint32_t inputSerial = 0;      // the last press or key

    // The popups by level, kept for the next of theirs, and who opened them from which level, the front one last: the events are its own.
    std::vector<std::unique_ptr<WaylandPopup>> popups;
    struct PopupOwner {
        std::size_t base = 0;
        PopupEvents events;
        std::optional<double> tickAt;
    };
    std::vector<PopupOwner> popupOwners;
    std::unique_ptr<WaylandDragIcon> dragIcon;   // of the last drag out, its renderer kept
    const wl_surface* pressOver = nullptr;       // where the left button went down, while it is held
    std::uint32_t pressSerial = 0;
    bool popupsDismissed = false;       // the compositor ended them, or the window's change did: told outside the reading of the events

    //@own: device pixels per point
    double Scale() const { return scale120 / 120.0; }

    //@own: whether the window stands free of what is beside it, with its corners and its shadow
    bool Free() const { return !now.tiled && !now.maximized && !now.fullScreen; }

    //@own: whether the host draws it a shadow and corners
    bool Framed() const { return Free() && !ownRoom; }

    //@own: the size of the body for a window's size, which is without the room of a frame of its own
    Size WithRoom(Size window) const {
        const Margins room = ownRoom.value_or(Margins{});
        return {window.width + room.left + room.right, window.height + room.top + room.bottom};
    }

    // Where the body is in the surface.
    struct Place {
        int left = 0, top = 0, right = 0, bottom = 0;   // the margins, points
        int x = 0, y = 0, width = 0, height = 0;        // the body in the canvas, pixels
        int canvasWidth = 0, canvasHeight = 0;
    };

    //@own: the margins that hold the shadow, each a whole number of points and of pixels where the scale allows it
    Place PlaceNow() const {
        const double scale = Scale();
        Place place;
        if (Framed()) {
            const Margins shadow = Window::ShadowMargins(scale);
            const int step = PointStep(scale);
            const auto margin = [&](double pixels) { return static_cast<int>(std::ceil(std::ceil(pixels) / scale / step)) * step; };
            place.left = margin(shadow.left), place.top = margin(shadow.top), place.right = margin(shadow.right), place.bottom = margin(shadow.bottom);
        }
        const auto pixels = [scale](double points) { return static_cast<int>(std::lround(points * scale)); };
        place.x = pixels(place.left), place.y = pixels(place.top), place.width = pixels(body.width), place.height = pixels(body.height);
        place.canvasWidth = std::max(pixels(place.left + body.width + place.right), place.x + place.width);
        place.canvasHeight = std::max(pixels(place.top + body.height + place.bottom), place.y + place.height);
        return place;
    }

    //@own: work for the thread of Run
    void Post(std::function<void()> work) {
        {
            const std::lock_guard<std::mutex> lock(postedMutex);
            posted.push_back(std::move(work));
        }
        eventfd_write(wake.file, 1);
    }

    //@own: a frame wanted, from any thread
    void RequestFrame() {
        if (!frameWanted.exchange(true)) eventfd_write(wake.file, 1);
    }

    //@own: a state notification to the caller
    void Notify(Window::Notification notification) {
        orderedInFlag = states->Visible(), closedFlag = states->Closed();
        if (callbacks.notification) callbacks.notification(notification);
    }

    bool Connect(std::string* error);
    void Bind(wl_registry* from, std::uint32_t name, std::string_view interface, std::uint32_t version);
    bool MakeSurface(std::string* error);
    void TakeSeat(std::uint32_t capabilities);
    void Apply();
    void Geometry();
    bool Draw(std::string* error);
    bool DrawBody(const Place& place, FrameRequest& request, std::string* error);
    bool EnsureShadow(bool active, std::string* error);
    bool HandOff(const Place& place, int state, Render::Bounds part, bool whole, std::string* error);
    void Move(Point to);
    void Press(int button, bool down, std::uint32_t serial);
    void Leave();
    void Send(PointerEvent::Type type, int button);
    void SetTitleBarShown(bool shown);
    void SetShape(wp_cursor_shape_device_v1_shape to);
    void Scroll(const PointerScroll& told);
    void Scrolled(const ScrollEvent& event);
    Window::Zone ZoneAt(Point point) const;
    void Key(std::optional<Runtime::Key> key, Runtime::KeyPhase phase, const std::string& text);
    void ToggleFullScreen();
    void ToggleZoom();
    void Configure();
    std::optional<double> NextTime() const;
    void Work() override;
    bool Ended() const override { return quit; }
    int Prepare(std::vector<pollfd>& files) override;
    void Answer(std::span<const pollfd> files) override;
    void End();
    void Break();
    WaylandPopup& PopupAt(std::size_t level);
    bool ShowPopup(std::size_t level, PopupRequest request, std::string* error);
    void HidePopups(std::size_t level);
    void EndPopups(std::size_t base);
    void DismissPopups();
    void StepPopups(double time);
    std::optional<double> TickTime(const PopupOwner& owner) const;
    Point PlaceOfPointer(Point to) const;
    void EditText(bool laidOut);
    Rect PopupArea() const;
    Runtime::DropOperation Dropped(Runtime::DropPhase phase, const wl_surface* on, Point to, const Runtime::Transfer& carried);
    Runtime::DropOperation RunDrag(const Runtime::Transfer& transfer, const DragPicture& picture);
};

//@own: the globals the host uses, each at the newest version it knows
void WindowHost::Impl::Bind(wl_registry* from, std::uint32_t name, std::string_view interface, std::uint32_t version) {
    const auto bind = [&]<class T, class D>(std::unique_ptr<T, D>& into, const wl_interface& what, std::uint32_t newest) {
        if (interface == what.name && !into) into.reset(static_cast<T*>(wl_registry_bind(from, name, &what, std::min(version, newest))));
    };
    bind(compositor, wl_compositor_interface, 5);
    bind(shell, xdg_wm_base_interface, 5);
    bind(viewporter, wp_viewporter_interface, 1);
    bind(scales, wp_fractional_scale_manager_v1_interface, 1);
    bind(decorations, zxdg_decoration_manager_v1_interface, 1);
    bind(cursors, wp_cursor_shape_manager_v1_interface, 1);
    bind(gestures, zwp_pointer_gestures_v1_interface, 1);
    bind(dataDevices, wl_data_device_manager_interface, 3);
    bind(alphas, wp_alpha_modifier_v1_interface, 1);
    bind(textInputs, zwp_text_input_manager_v3_interface, 1);
    if (version >= 5) bind(seat, wl_seat_interface, 9);
    if (interface != wl_output_interface.name) return;
    Output& output = *outputs.emplace_back(std::make_unique<Output>());
    output.name = name;
    output.output.reset(static_cast<wl_output*>(wl_registry_bind(from, name, &wl_output_interface, std::min(version, 2u))));
    static constexpr wl_output_listener told = {
        [](void* data, wl_output*, std::int32_t, std::int32_t, std::int32_t, std::int32_t, std::int32_t, const char*, const char*, std::int32_t transform) {
            static_cast<Output*>(data)->turned = (transform & 1) != 0;
        },
        [](void* data, wl_output*, std::uint32_t flags, std::int32_t width, std::int32_t height, std::int32_t) {
            if ((flags & WL_OUTPUT_MODE_CURRENT) != 0) static_cast<Output*>(data)->width = width, static_cast<Output*>(data)->height = height;
        },
        [](void*, wl_output*) {},
        [](void*, wl_output*, std::int32_t) {},
        [](void*, wl_output*, const char*) {},
        [](void*, wl_output*, const char*) {},
    };
    wl_output_add_listener(output.output.get(), &told, &output);
}

//@own: the session's compositor and its globals
bool WindowHost::Impl::Connect(std::string* error) {
    display.reset(wl_display_connect(nullptr));
    if (!display) return Fail(error, "no Wayland compositor answers (WAYLAND_DISPLAY)");
    registry.reset(wl_display_get_registry(display.get()));
    static constexpr wl_registry_listener globals = {
        [](void* data, wl_registry* from, std::uint32_t name, const char* interface, std::uint32_t version) { static_cast<Impl*>(data)->Bind(from, name, interface, version); },
        [](void* data, wl_registry*, std::uint32_t name) {
            auto& impl = *static_cast<Impl*>(data);
            std::erase_if(impl.outputs, [&](const std::unique_ptr<Output>& each) {
                if (each->name != name) return false;
                if (impl.onOutput == each->output.get()) impl.onOutput = nullptr;
                return true;
            });
        },
    };
    wl_registry_add_listener(registry.get(), &globals, this);
    wl_display_roundtrip(display.get());
    if (!compositor || !shell || !viewporter) return Fail(error, "the Wayland compositor lacks wl_compositor, xdg_wm_base or wp_viewporter");
    static constexpr xdg_wm_base_listener alive = {[](void*, xdg_wm_base* base, std::uint32_t serial) { xdg_wm_base_pong(base, serial); }};
    xdg_wm_base_add_listener(shell.get(), &alive, this);
    if (seat) {
        if (textInputs && callbacks.text && callbacks.composition && callbacks.caret)
            textInput = std::make_unique<WaylandTextInput>(textInputs.get(), seat.get(),
                                                           TextInputEvents{[this](const std::string& utf8) { callbacks.text(utf8), RequestFrame(); },
                                                                           [this](const std::string& utf8, std::size_t caret) { callbacks.composition(utf8, caret), RequestFrame(); },
                                                                           [this] { RequestFrame(); }});
        if (dataDevices) dataDevice = std::make_unique<WaylandDataDevice>(display.get(), dataDevices.get(), seat.get());
        if (dataDevice && (callbacks.drop || callbacks.transfer))
            dataDevice->SetDrops([this](Runtime::DropPhase phase, const wl_surface* on, Point to, const Runtime::Transfer& carried) { return Dropped(phase, on, to, carried); });
        static constexpr wl_seat_listener seats = {
            [](void* data, wl_seat*, std::uint32_t capabilities) { static_cast<Impl*>(data)->TakeSeat(capabilities); },
            [](void*, wl_seat*, const char*) {},
        };
        wl_seat_add_listener(seat.get(), &seats, this);
    }
    return true;
}

//@own: the window's surface with its role, committed bare so the compositor configures it; it shows once it has a picture
bool WindowHost::Impl::MakeSurface(std::string* error) {
    surface.reset(wl_compositor_create_surface(compositor.get()));
    static constexpr wl_surface_listener places = {
        [](void* data, wl_surface*, wl_output* output) { static_cast<Impl*>(data)->onOutput = output; },
        [](void* data, wl_surface*, wl_output* output) {
            if (static_cast<Impl*>(data)->onOutput == output) static_cast<Impl*>(data)->onOutput = nullptr;
        },
        [](void*, wl_surface*, std::int32_t) {},
        [](void*, wl_surface*, std::uint32_t) {},
    };
    wl_surface_add_listener(surface.get(), &places, this);
    viewport.reset(wp_viewporter_get_viewport(viewporter.get(), surface.get()));
    if (scales) {
        fractional.reset(wp_fractional_scale_manager_v1_get_fractional_scale(scales.get(), surface.get()));
        static constexpr wp_fractional_scale_v1_listener preferred = {[](void* data, wp_fractional_scale_v1*, std::uint32_t scale) {
            auto& impl = *static_cast<Impl*>(data);
            if (scale == 0 || scale == impl.scale120) return;
            impl.scale120 = scale;
            impl.mustDraw = true;
            impl.popupsDismissed = true;
            if (impl.mapped && impl.callbacks.resized) impl.callbacks.resized(impl.body, impl.Scale());
        }};
        wp_fractional_scale_v1_add_listener(fractional.get(), &preferred, this);
    }
    shellSurface.reset(xdg_wm_base_get_xdg_surface(shell.get(), surface.get()));
    static constexpr xdg_surface_listener configures = {[](void* data, xdg_surface* of, std::uint32_t serial) {
        xdg_surface_ack_configure(of, serial);
        static_cast<Impl*>(data)->Configure();
    }};
    xdg_surface_add_listener(shellSurface.get(), &configures, this);
    toplevel.reset(xdg_surface_get_toplevel(shellSurface.get()));
    static constexpr xdg_toplevel_listener windows = {
        [](void* data, xdg_toplevel*, std::int32_t width, std::int32_t height, wl_array* list) {
            Configured& next = static_cast<Impl*>(data)->coming;
            next = {width, height};
            const std::span<const std::uint32_t> told(static_cast<const std::uint32_t*>(list->data), list->size / sizeof(std::uint32_t));
            for (const std::uint32_t state : told) switch (state) {
                case XDG_TOPLEVEL_STATE_ACTIVATED: next.active = true; break;
                case XDG_TOPLEVEL_STATE_MAXIMIZED: next.maximized = true; break;
                case XDG_TOPLEVEL_STATE_FULLSCREEN: next.fullScreen = true; break;
                case XDG_TOPLEVEL_STATE_RESIZING: next.resizing = true; break;
                case XDG_TOPLEVEL_STATE_TILED_LEFT:
                case XDG_TOPLEVEL_STATE_TILED_RIGHT:
                case XDG_TOPLEVEL_STATE_TILED_TOP:
                case XDG_TOPLEVEL_STATE_TILED_BOTTOM: next.tiled = true; break;
                default: break;
                }
        },
        [](void* data, xdg_toplevel*) { static_cast<Impl*>(data)->states->PerformClose(false); },
        [](void*, xdg_toplevel*, std::int32_t, std::int32_t) {},
        [](void*, xdg_toplevel*, wl_array*) {},
    };
    xdg_toplevel_add_listener(toplevel.get(), &windows, this);
    xdg_toplevel_set_title(toplevel.get(), program_invocation_short_name);
    xdg_toplevel_set_app_id(toplevel.get(), program_invocation_short_name);
    if (decorations) {
        decoration.reset(zxdg_decoration_manager_v1_get_toplevel_decoration(decorations.get(), toplevel.get()));
        zxdg_toplevel_decoration_v1_set_mode(decoration.get(), ZXDG_TOPLEVEL_DECORATION_V1_MODE_CLIENT_SIDE);
    }
    wl_surface_commit(surface.get());
    while (!configured)
        if (wl_display_roundtrip(display.get()) < 0) return Fail(error, std::string("the Wayland connection failed: ") + std::strerror(wl_display_get_error(display.get())));
    swapchain = SwapchainWindow::Create(gpu, display.get(), surface.get(), error);
    return swapchain != nullptr;
}

//@own: the seat's pointer and keyboard taken as they come, given back as they go
void WindowHost::Impl::TakeSeat(std::uint32_t capabilities) {
    if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) == 0) keyboard.reset();
    else if (!keyboard)
        keyboard = std::make_unique<WaylandKeyboard>(wl_seat_get_keyboard(seat.get()),
                                                     KeyboardEvents{[this](std::optional<Runtime::Key> key, Runtime::KeyPhase phase, const std::string& text) { Key(key, phase, text); },
                                                                    [this] { ToggleFullScreen(); },
                                                                    [this](Runtime::KeyModifiers held) {
                                                                        if (held.option != optionDown) {
                                                                            optionDown = held.option;
                                                                            if (callbacks.optionKey) callbacks.optionKey(optionDown);
                                                                        }
                                                                        if (popupOwners.empty() || popupOwners.back().events.windowKeys) return;
                                                                        if (const auto told = popupOwners.back().events.modifiers) told(held);
                                                                    },
                                                                    [this](std::uint32_t serial) {
                                                                        inputSerial = serial;
                                                                        if (dataDevice) dataDevice->SetSerial(serial);
                                                                    }});
    if ((capabilities & WL_SEAT_CAPABILITY_POINTER) == 0) pointer.reset();
    else if (!pointer)
        pointer = std::make_unique<WaylandPointer>(wl_seat_get_pointer(seat.get()), cursors.get(), gestures.get(),
                                                   PointerEvents{[this](const wl_surface* on, Point to) { over = on, inside = true, Move(to); }, [this] { Leave(); }, [this](Point to) { Move(to); },
                                                                 [this](int button, bool down, std::uint32_t serial) { Press(button, down, serial); },
                                                                 [this](const PointerScroll& told) { Scroll(told); }, [this](const ScrollEvent& event) { Scrolled(event); }});
}

//@own: a configure taken whole: its size, else the window's own, and its states, each told as it changes
void WindowHost::Impl::Configure() {
    using Window::Notification;
    const Configured before = std::exchange(now, coming);
    const bool first = !configured;
    configured = mustDraw = true;
    const Size told = WithRoom({static_cast<double>(now.width), static_cast<double>(now.height)});
    const Size size{now.width > 0 ? told.width : floating.width, now.height > 0 ? told.height : floating.height};
    const bool resized = size.width != body.width || size.height != body.height;
    body = size;
    if (Free() && !first) floating = body;
    maximizedFlag = now.maximized;
    if (now.fullScreen != before.fullScreen) {
        if (now.fullScreen) Notify(Notification::WillEnterFullScreen);
        else Notify(Notification::WillExitFullScreen);
        fullScreenFlag = now.fullScreen;
        titleBarShown = false;
        Notify(now.fullScreen ? Notification::DidEnterFullScreen : Notification::DidExitFullScreen);
    }
    if (now.resizing != before.resizing && callbacks.liveResize) callbacks.liveResize(now.resizing);
    if (now.active != before.active && callbacks.activation) callbacks.activation(now.active);
    if (resized && callbacks.resized) callbacks.resized(body, Scale());
    // A popup that grabs is told by the compositor when it is over; the focus may leave the window for it.
    const bool grabs = std::ranges::any_of(popups, [](const std::unique_ptr<WaylandPopup>& each) { return each->Grabs(); });
    if (!first && (resized || (before.active && !now.active && !grabs))) popupsDismissed = true;
}

//@own: what the next commit says of the surface: its logical size, the body in it and where it takes the pointer
void WindowHost::Impl::Geometry() {
    const Place place = PlaceNow();
    const int width = static_cast<int>(body.width), height = static_cast<int>(body.height);
    wp_viewport_set_destination(viewport.get(), place.left + width + place.right, place.top + height + place.bottom);
    const Margins room = ownRoom.value_or(Margins{});
    const int inX = place.left + static_cast<int>(room.left), inY = place.top + static_cast<int>(room.top);
    const int windowWidth = width - static_cast<int>(room.left + room.right), windowHeight = height - static_cast<int>(room.top + room.bottom);
    xdg_surface_set_window_geometry(shellSurface.get(), inX, inY, windowWidth, windowHeight);
    const Size least = Window::MinBodySize();
    // A panel comes at a fixed size, which a tiling compositor reads as a window to leave free; once it is there it may be sized.
    const bool fixed = fixedSize || (toolbar.utility && !mapped);
    xdg_toplevel_set_min_size(toplevel.get(), fixed ? windowWidth : Window::CeilToInt(least.width), fixed ? windowHeight : Window::CeilToInt(least.height));
    xdg_toplevel_set_max_size(toplevel.get(), fixed ? windowWidth : 0, fixed ? windowHeight : 0);
    const Owned<wl_region, wl_region_destroy> takes(wl_compositor_create_region(compositor.get()));
    wl_region_add(takes.get(), inX, inY, windowWidth, windowHeight);
    if (Free() && !fixedSize)
        for (const Rect& edge : Window::ResizeRects(body)) {
            const int x = static_cast<int>(std::floor(edge.x)), y = static_cast<int>(std::floor(edge.y));
            wl_region_add(takes.get(), place.left + x, place.top + y, static_cast<int>(std::ceil(edge.x + edge.width)) - x, static_cast<int>(std::ceil(edge.y + edge.height)) - y);
        }
    wl_surface_set_input_region(surface.get(), takes.get());
    // What is under an opaque body need not be drawn; its corners, when it has them, let what is behind through.
    const Owned<wl_region, wl_region_destroy> opaque(wl_compositor_create_region(compositor.get()));
    const int corner = Free() ? Window::CornerCapInset + 1 : 0;
    if (!ownRoom) {
        wl_region_add(opaque.get(), place.left, place.top + corner, width, height - 2 * corner);
        wl_region_add(opaque.get(), place.left + corner, place.top, width - 2 * corner, height);
    }
    wl_surface_set_opaque_region(surface.get(), opaque.get());
}

//@own: a state's shadow and inner rim given to the renderer at the scale the window has, painted once for each
bool WindowHost::Impl::EnsureShadow(bool active, std::string* error) {
    const double scale = Scale();
    Shadow& shadow = shadows[active ? 1 : 0];
    if (shadow.scale == scale) return true;
    Timing::Scope timing("kit.build");
    FrameRequest reference{};
    reference.bodyWidthPx = reference.bodyHeightPx = static_cast<int>(std::ceil(420.0 * scale));
    reference.scale = scale;
    reference.active = active;
    ShadowImage image = callbacks.shadow(reference);
    if (image.shadow.width == 0) return Fail(error, "no shadow was painted for the reference frame of the shadow pieces");
    Window::CutBodyOutOfShadow(image.shadow, reference.bodyWidthPx, reference.bodyHeightPx, scale, image.marginPx);
    Window::NinePatch patch;
    if (!Window::MakeShadowPatch(image.shadow, &patch, error)) return false;
    const Margins& m = image.marginPx;
    shadow.margins = {static_cast<int>(m.left), static_cast<int>(m.top), static_cast<int>(m.right), static_cast<int>(m.bottom)};
    if (!renderer->SetShadow(active ? 1 : 0, patch, shadow.margins, error)) return false;
    const Image rim = image.borderWidthPt > 0.0 ? Material::CornerBorderImage(scale, image.borderWidthPt) : Image{};
    renderer->SetBorder(active ? 1 : 0, rim.width > 0 ? &rim : nullptr, image.borderAlpha, image.borderWhite);
    shadow.scale = scale;
    return true;
}

//@own: a part of the body, or the whole layer with the shadow, put on the canvas where it lies
bool WindowHost::Impl::HandOff(const Place& place, int state, Render::Bounds part, bool whole, std::string* error) {
    const WindowRenderer::ShadowMargins m = state >= 0 ? shadows[static_cast<std::size_t>(state)].margins : WindowRenderer::ShadowMargins{};
    if (whole) part = {-m.left, -m.top, place.width + m.left + m.right, place.height + m.top + m.bottom};
    if (part.w <= 0 || part.h <= 0) return true;
    const int rows = std::max(1, kLargestDispatch / part.w);
    for (int y = 0; y < part.h; y += rows) {
        const Render::Bounds band{part.x + m.left, part.y + y + m.top, part.w, std::min(rows, part.h - y)};
        if (!renderer->HandOffAt(state, band, *canvas, place.x + part.x, place.y + part.y + y, error)) return false;
    }
    return true;
}

//@own: the layers brought to the request and drawn, and what changed put on the canvas; nothing presented yet
bool WindowHost::Impl::DrawBody(const Place& place, FrameRequest& request, std::string* error) {
    if (!renderer && !(renderer = WindowRenderer::Create(gpu, error))) return false;
    bool whole = std::exchange(owesWhole, false);
    if (bodyWidth != place.width || bodyHeight != place.height) {
        if (!renderer->Resize(place.width, place.height, error)) return false;
        bodyWidth = place.width, bodyHeight = place.height;
        whole = true;
    }
    renderer->SetDeviceScale(request.scale);
    const double corner = Framed() ? request.scale : 0.0;
    if (cornerScale != corner) {
        const Image mask = corner > 0.0 ? Material::CornerMaskImage(corner) : Image{};
        renderer->SetCorner(mask.width > 0 ? &mask : nullptr, mask.width > 0 ? (mask.width - 1) / 2 : 0);
        cornerScale = corner;
        whole = true;
    }
    const int state = Framed() ? (now.active ? 1 : 0) : -1;
    if (state >= 0) {
        whole = whole || shadows[static_cast<std::size_t>(state)].scale != request.scale;
        if (!EnsureShadow(now.active, error)) return false;
    }
    if (state != shownState) {
        renderer->SetActiveState(state);
        shownState = state;
        whole = true;
    }
    if (!canvas || canvas->Width() != place.canvasWidth || canvas->Height() != place.canvasHeight) {
        canvas.reset();
        canvas = GpuSurface::Create(gpu, place.canvasWidth, place.canvasHeight, error, GpuSurface::Kind::Screen);
        // The margins past the shadow's own are never written again.
        const auto clear = [&](VkCommandBuffer commands) {
            const VkClearColorValue nothing{};
            const VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(commands, canvas->Image(), VK_IMAGE_LAYOUT_GENERAL, &nothing, 1, &all);
        };
        if (!canvas || !canvas->Render(clear, error)) return false;
        whole = true;
    }
    if (!callbacks.layers(request, *renderer, error)) return false;
    WindowRenderer::Drawn drawn;
    if (!renderer->Draw(Now(), &drawn, error)) return false;
    // A throttled backdrop wants a frame at a time of its own (Update::NextTime).
    backdropAt = std::isfinite(drawn.nextTime) ? std::optional(drawn.nextTime) : std::nullopt;
    Render::Bounds part;
    if (drawn.drew) {
        const int x = std::clamp(drawn.presented.x, 0, place.width), y = std::clamp(drawn.presented.y, 0, place.height);
        part = {x, y, std::clamp(drawn.presented.x + drawn.presented.w, x, place.width) - x, std::clamp(drawn.presented.y + drawn.presented.h, y, place.height) - y};
    }
    mustDraw = mustDraw || whole || (part.w > 0 && part.h > 0);
    return HandOff(place, state, part, whole, error);
}

//@own: one frame, presented when it changed anything; its frame callback paces the next one either way
bool WindowHost::Impl::Draw(std::string* error) {
    Timing::Scope timing("frame");
    const double started = Now();
    if (!firstFrame) firstFrame = started;
    const Place place = PlaceNow();
    FrameRequest request{place.width, place.height, Scale(), now.active, started - *firstFrame, now.fullScreen, titleBarShown};
    frameWanted = false;
    // A path the render port has not read throws, naming itself.
    bool drawn = false;
    try {
        drawn = DrawBody(place, request, error);
    } catch (const std::exception& e) {
        Fail(error, e.what());
    }
    if (!drawn) {
        // The window goes on showing the last frame it has; one that never showed anything, or whose device is gone, has nothing to go on with.
        if (!mapped || gpu->Lost()) return false;
        if (renderer) renderer->Invalidate();
        owesWhole = true, mustDraw = false;
        const std::string why = error != nullptr ? *error : std::string();
        if (std::exchange(lostFrame, why) == why) return true;
        std::fprintf(stderr, "WindowHost: a frame was not drawn: %s\n", why.c_str());
        if (callbacks.frameLost) callbacks.frameLost(why);
        return true;
    }
    caretDue = true;
    frameCallback.reset(wl_surface_frame(surface.get()));
    static constexpr wl_callback_listener next = {[](void* data, wl_callback*, std::uint32_t) { static_cast<Impl*>(data)->frameCallback.reset(); }};
    wl_callback_add_listener(frameCallback.get(), &next, this);
    if (!mustDraw) {
        wl_surface_commit(surface.get());
        return true;
    }
    Geometry();
    if (!swapchain->Show(*canvas, error)) return false;
    const bool first = !std::exchange(mapped, true);
    mustDraw = first && toolbar.utility;   // the panel's sizes let go of
    presentedWidth = place.width, presentedHeight = place.height;
    ++framesPresented;
    return true;
}

//@own: what of the window a body point is in; in full screen all of it is the content's
Window::Zone WindowHost::Impl::ZoneAt(Point point) const {
    if (now.fullScreen) return Window::Zone::Client;
    if (ownRoom) return callbacks.takesPointer && callbacks.takesPointer(point) ? Window::Zone::Client : Window::Zone::Caption;
    return Window::HitTest(body, point, !fixedSize && !now.maximized, toolbar, callbacks.takesPointer && callbacks.takesPointer(point));
}

//@own: the pointer's shape over the window
void WindowHost::Impl::SetShape(wp_cursor_shape_device_v1_shape to) {
    if (pointer) pointer->SetShape(to);
}

//@own: a pointer event at the pointer's place; in full screen the title bar's buttons are reached only while it is shown
void WindowHost::Impl::Send(PointerEvent::Type type, int button) {
    using Type = PointerEvent::Type;
    if (!callbacks.pointer) return;
    PointerEvent event{type, at, button, type == Type::Down || type == Type::Up ? clicks : 1, keyboard ? keyboard->Modifiers() : Runtime::KeyModifiers{}};
    if (now.fullScreen && type != Type::Leave && type != Type::Cancel) {
        if (pressed == 0 || type == Type::Down) SetTitleBarShown(Window::FullScreenTitleBarShown(titleBarShown, event.position, Scale()));
        if (!titleBarShown) {
            if (callbacks.contentPointer) callbacks.contentPointer(event);
            return;
        }
    }
    callbacks.pointer(event);
}

//@own: the full-screen title bar down or up: a new frame, and a Leave when it goes up, its buttons out of reach
void WindowHost::Impl::SetTitleBarShown(bool shown) {
    if (shown == titleBarShown) return;
    titleBarShown = shown;
    if (!shown && callbacks.pointer) callbacks.pointer(PointerEvent{PointerEvent::Type::Leave, {}, 0});
    RequestFrame();
}

//@own: the pointer moved to a surface point: the content's while a press on it lasts or where it is; over the title bar and the edges it has left the content
void WindowHost::Impl::Move(Point to) {
    at = PlaceOfPointer(to);
    if (!popupOwners.empty()) {
        SetShape(WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
        const auto told = popupOwners.back().events.pointer;   // which may end the popups, and with them itself
        told({PointerEvent::Type::Move, at, 0, 1, keyboard ? keyboard->Modifiers() : Runtime::KeyModifiers{}});
        return;
    }
    if (titlePress) {
        if (std::hypot(at.x - titlePress->at.x, at.y - titlePress->at.y) < kDragDistance) return;
        const std::uint32_t serial = titlePress->serial;
        titlePress.reset();
        clickButton = -1;
        xdg_toplevel_move(toplevel.get(), seat.get(), serial);
        return;
    }
    const Window::Zone zone = pressed != 0 ? Window::Zone::Client : ZoneAt(at);
    const bool content = zone == Window::Zone::Client;
    if (const std::optional<ColumnResize> column = content && callbacks.columnResize ? callbacks.columnResize(at) : std::nullopt)
        SetShape(*column == ColumnResize::OnlyLeft    ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_W_RESIZE
                 : *column == ColumnResize::OnlyRight ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_E_RESIZE
                 : *column == ColumnResize::OnlyUp    ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_N_RESIZE
                 : *column == ColumnResize::OnlyDown  ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_S_RESIZE
                 : *column == ColumnResize::UpDown    ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_ROW_RESIZE
                                                      : WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_COL_RESIZE);
    else SetShape(content && callbacks.overText && callbacks.overText(at) ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT : ShapeOf(zone));
    if (content) Send(PointerEvent::Type::Move, 0);
    else if (overContent) Send(PointerEvent::Type::Leave, 0);
    overContent = content;
}

//@own: the pointer is another surface's
void WindowHost::Impl::Leave() {
    inside = false, over = pressOver = nullptr;
    titlePress.reset();
    if (!popupOwners.empty()) return;
    if (std::exchange(pressed, 0u) != 0) Send(PointerEvent::Type::Cancel, 0);
    if (std::exchange(overContent, false)) Send(PointerEvent::Type::Leave, 0);
    if (now.fullScreen) SetTitleBarShown(false);
}

//@own: a button: the edges size the window, the title bar moves it or on a double click zooms it, the rest is the content's
void WindowHost::Impl::Press(int button, bool down, std::uint32_t serial) {
    if (dataDevice) dataDevice->SetSerial(serial);
    if (down) inputSerial = serial;
    // The press may take the caret elsewhere: what was being composed stays where it was.
    if (down && textInput) textInput->Finish();
    if (button == 0) pressOver = down ? over : nullptr, pressSerial = serial;
    const auto count = [&] {
        const double time = Now();
        const bool again = button == clickButton && time - clickTime <= kDoubleClickSeconds && std::hypot(at.x - clickAt.x, at.y - clickAt.y) <= kDoubleClickDistance;
        clicks = again ? clicks + 1 : 1;
        clickButton = button, clickTime = time, clickAt = at;
    };
    if (!popupOwners.empty()) {
        if (button > 1) return;
        if (down) count();
        const auto told = popupOwners.back().events.pointer;
        told({down ? PointerEvent::Type::Down : PointerEvent::Type::Up, at, button, clicks, keyboard ? keyboard->Modifiers() : Runtime::KeyModifiers{}});
        return;
    }
    const unsigned bit = 1u << static_cast<unsigned>(std::clamp(button, 0, 31));
    if (!down) {
        titlePress.reset();
        if ((pressed & bit) != 0) {
            pressed &= ~bit;
            Send(PointerEvent::Type::Up, button);
            if (pressed != 0) return;
            const Place place = PlaceNow();
            Move({at.x + place.left, at.y + place.top});   // what is under the pointer now that nothing holds it
        }
        return;
    }
    count();
    const Window::Zone zone = pressed != 0 ? Window::Zone::Client : ZoneAt(at);
    if (zone == Window::Zone::Client) {
        Send(PointerEvent::Type::Down, button);
        pressed |= bit, overContent = true;
        return;
    }
    if (button == 1 && zone == Window::Zone::Caption) {
        const Place place = PlaceNow();
        xdg_toplevel_show_window_menu(toplevel.get(), seat.get(), serial, static_cast<int>(at.x) + place.left, static_cast<int>(at.y) + place.top);
    }
    if (button != 0) return;
    if (const std::uint32_t edge = EdgeOf(zone); edge != XDG_TOPLEVEL_RESIZE_EDGE_NONE) {
        xdg_toplevel_resize(toplevel.get(), seat.get(), serial, edge);
    } else if (zone == Window::Zone::Caption) {
        // The title bar's double click: the default action is Fill (WindowBehavior.md "Title bar double-click"), the zoom; Control suppresses it.
        if (clicks == 2) {
            clickButton = -1;
            if (!keyboard || !keyboard->Modifiers().control) ToggleZoom();
        } else {
            titlePress = TitlePress{at, serial};
        }
    }
}

//@own: a scroll event at the pointer; nothing in full screen with the title bar up, as the host of Windows
void WindowHost::Impl::Scrolled(const ScrollEvent& event) {
    if (!callbacks.scroll || (now.fullScreen && !titleBarShown)) return;
    ScrollEvent placed = event;
    placed.position = at;
    if (keyboard) {
        const Runtime::KeyModifiers held = keyboard->Modifiers();
        placed.modifiers = {held.shift, held.control || event.modifiers.control, held.option};
    }
    callbacks.scroll(placed);
}

//@own: a pointer frame's scroll: the popups' own wheel, or the window's
void WindowHost::Impl::Scroll(const PointerScroll& told) {
    if (!popupOwners.empty()) {
        gesture.Reset();
        const double lines = told.finger ? told.points[0] / kNotchPoints : told.turned[0] / 120.0;
        const auto wheel = popupOwners.back().events.wheel;
        if (lines != 0.0 && wheel) wheel(at, lines);
        return;
    }
    for (const ScrollEvent& event : gesture.Of(told, keyboard && keyboard->Modifiers().shift)) Scrolled(event);
}

//@own: a key to the popups that take them, else to the caller, then what it types, each asking for a frame when it is taken
void WindowHost::Impl::Key(std::optional<Runtime::Key> key, Runtime::KeyPhase phase, const std::string& text) {
    if (dataDevice && dataDevice->Drag() == WaylandDataDevice::DragState::Held) {
        if (key == Runtime::Key::Escape) dataDevice->CancelDrag();
        return;
    }
    if (!popupOwners.empty() && !popupOwners.back().events.windowKeys) {
        const auto told = popupOwners.back().events.key;
        if (key && told) told(*key, phase);
        return;
    }
    if (key && callbacks.key && callbacks.key(*key, phase, keyboard ? keyboard->Modifiers() : Runtime::KeyModifiers{})) RequestFrame();
    if (text.empty() || !callbacks.text) return;
    callbacks.text(text);
    RequestFrame();
}

//@own: the compositor asked for full screen, or out of it
void WindowHost::Impl::ToggleFullScreen() {
    if (now.fullScreen) xdg_toplevel_unset_fullscreen(toplevel.get());
    else xdg_toplevel_set_fullscreen(toplevel.get(), nullptr);
}

//@own: the compositor asked for the maximized state, or out of it
void WindowHost::Impl::ToggleZoom() {
    if (now.maximized) xdg_toplevel_unset_maximized(toplevel.get());
    else if (!now.fullScreen && !fixedSize) xdg_toplevel_set_maximized(toplevel.get());
}

//@own: the earliest of the times something was asked for at
std::optional<double> WindowHost::Impl::NextTime() const {
    std::optional<double> next = keyboard ? keyboard->NextRepeat() : std::nullopt;
    const auto take = [&](const std::optional<double>& each) {
        if (each && (!next || *each < *next)) next = each;
    };
    take(frameAt), take(backdropAt), take(callAt);
    if (accessibility) take(accessibility->NextTime());
    for (const PopupOwner& owner : popupOwners) take(TickTime(owner));
    // A fade whose pictures nobody asks for still ends.
    if (std::ranges::any_of(popups, [](const std::unique_ptr<WaylandPopup>& each) { return each->Fading(); })) take(Now() + kPopupPatience);
    return next;
}

//@own: the window is over, its host told
void WindowHost::Impl::End() {
    if (std::exchange(quit, true)) return;
    HidePopups(0);
    popupOwners.clear();
    if (accessibility) accessibility->Close();
    if (callbacks.closed) callbacks.closed();
}

//@own: a connection that failed ends the window with the exit code 1
void WindowHost::Impl::Break() {
    std::fprintf(stderr, "WindowHost: the Wayland connection failed: %s\n", std::strerror(wl_display_get_error(display.get())));
    exitCode = 1;
    End();
}

//@own: what was posted, what is due, a frame when one is wanted and the compositor wants it
void WindowHost::Impl::Work() {
    if (wl_display_dispatch_pending(display.get()) < 0) return Break();
    std::vector<std::function<void()>> work;
    {
        const std::lock_guard<std::mutex> lock(postedMutex);
        work.swap(posted);
    }
    for (const std::function<void()>& each : work) each();
    const double time = Now();
    if (keyboard) keyboard->Repeat(time);
    for (std::optional<double>* each : {&frameAt, &backdropAt})
        if (*each && **each <= time) each->reset(), frameWanted = true;
    if (callAt && *callAt <= time) {
        callAt.reset();
        std::exchange(callIn, nullptr)();
    }
    StepPopups(time);
    if (quit) return;
    // A configure is answered at once; everything else waits for the compositor's own time.
    std::string error;
    if (orderedInFlag && configured && (mustDraw || (frameWanted && !frameCallback)) && !Draw(&error)) {
        std::fprintf(stderr, "WindowHost: %s\n", error.c_str());
        exitCode = 1;
        End();
    }
    if (quit) return;
    if (std::exchange(caretDue, false)) {
        EditText(true);
        if (accessibility) accessibility->Changed();
    }
    if (accessibility) accessibility->Work(Now());
}

//@own: the connection made ready to be read, and the time of what is due next
int WindowHost::Impl::Prepare(std::vector<pollfd>& files) {
    reading = false;
    while (wl_display_prepare_read(display.get()) != 0)
        if (wl_display_dispatch_pending(display.get()) < 0) return Break(), 0;
    reading = true;
    const bool ready = mustDraw || (frameWanted && !frameCallback) || quit || popupsDismissed ||
                       std::ranges::any_of(popups, [](const std::unique_ptr<WaylandPopup>& each) { return each->Ready(); });
    const bool full = wl_display_flush(display.get()) < 0 && errno == EAGAIN;
    int wait = -1;
    if (const std::optional<double> next = NextTime()) wait = static_cast<int>(std::clamp(std::ceil((*next - Now()) * 1000.0), 0.0, 60000.0));
    files.push_back({wl_display_get_fd(display.get()), static_cast<short>(full ? POLLIN | POLLOUT : POLLIN), 0});
    files.push_back({wake.file, POLLIN, 0});
    files.push_back({settings ? settings->Descriptor() : -1, POLLIN, 0});
    files.push_back({dataDevice ? dataDevice->Descriptor() : -1, POLLIN, 0});
    if (accessibility) accessibility->Prepare(files);
    return ready ? 0 : wait;
}

//@own: what came on the connection, the wakes and the desktop's settings
void WindowHost::Impl::Answer(std::span<const pollfd> files) {
    if (!reading) return;
    if ((files[0].revents & (POLLIN | POLLERR | POLLHUP)) != 0) {
        if (wl_display_read_events(display.get()) < 0) return Break();
    } else {
        wl_display_cancel_read(display.get());
    }
    if (files[1].revents != 0) {
        eventfd_t told = 0;
        eventfd_read(wake.file, &told);
    }
    if (files[2].revents != 0) settings->Dispatch();
    if (accessibility && std::ranges::any_of(files.subspan(4), [](const pollfd& file) { return file.revents != 0; })) accessibility->Come();
    // Before the events, which may put another drag in the place of this one.
    if (files[3].revents != 0) dataDevice->ReadDrag();
    if (wl_display_dispatch_pending(display.get()) < 0) Break();
}

//@own: a level's popup, made on first use
WaylandPopup& WindowHost::Impl::PopupAt(std::size_t level) {
    while (popups.size() <= level)
        popups.push_back(std::make_unique<WaylandPopup>(gpu, WaylandPopup::Globals{display.get(), compositor.get(), shell.get(), viewporter.get(), alphas.get(), seat.get()},
                                                        [this] { popupsDismissed = true; }));
    return *popups[level];
}

// A popup comes out of the open one under it: the compositor takes a menu's submenu for a part of it.
//@own: a level's popup shown over the one under it, or over the window
bool WindowHost::Impl::ShowPopup(std::size_t level, PopupRequest request, std::string* error) {
    WaylandPopup& popup = PopupAt(level);
    // One that comes again leaves with those out of it; one that is there keeps them.
    if (!popup.Open()) HidePopups(level);
    WaylandPopup::Parent parent{shellSurface.get(), {0.0, 0.0, body.width, body.height}, {}, false};
    for (std::size_t under = level; under-- > 0;)
        if (popups[under]->Open()) {
            parent = popups[under]->AsParent();
            break;
        }
    const bool owned = std::ranges::any_of(popupOwners, [level](const PopupOwner& owner) { return owner.base <= level; });
    const std::optional<std::uint32_t> grab = owned && !request.passes && inputSerial != 0 ? std::optional(inputSerial) : std::nullopt;
    return popup.Show(std::move(request), parent, Scale(), grab, owned, error);
}

//@own: the popups from a level gone at once, the last of them first as each is the next one's parent
void WindowHost::Impl::HidePopups(std::size_t level) {
    for (std::size_t i = popups.size(); i-- > level;) popups[i]->Hide();
}

//@own: the pointer and the keys the popups' under a level, or the window's again
void WindowHost::Impl::EndPopups(std::size_t base) {
    if (std::erase_if(popupOwners, [base](const PopupOwner& owner) { return owner.base >= base; }) == 0 || !popupOwners.empty()) return;
    pressed = 0, overContent = false;
    RequestFrame();
}

//@own: every owner told that its popups are over, the front one first
void WindowHost::Impl::DismissPopups() {
    std::vector<std::function<void()>> all;
    for (std::size_t i = popupOwners.size(); i-- > 0;) all.push_back(popupOwners[i].events.dismissed);
    for (const std::function<void()>& dismissed : all)
        if (dismissed) dismissed();
}

//@own: when an owner is told of its time: with the popups' next picture, or soon after when nobody asks for one
std::optional<double> WindowHost::Impl::TickTime(const PopupOwner& owner) const {
    if (!owner.tickAt) return std::nullopt;
    const bool awaits = std::ranges::any_of(popups, [](const std::unique_ptr<WaylandPopup>& each) { return each->Open() && each->Awaits(); });
    return *owner.tickAt + (awaits ? kPopupPatience : 0.0);
}

//@own: the popups' end told, the owners whose time has come, any of which may end itself, and the pictures there are to show
void WindowHost::Impl::StepPopups(double time) {
    if (std::exchange(popupsDismissed, false)) DismissPopups();
    std::vector<std::function<void()>> due;
    for (PopupOwner& owner : popupOwners)
        if (const std::optional<double> at = TickTime(owner); at && *at <= time + 0.0005) owner.tickAt.reset(), due.push_back(owner.events.tick);
    for (const std::function<void()>& tick : due)
        if (tick) tick();
    if (!due.empty()) EditText(false);
    std::string error;
    // The last first: a fade that ends takes a popup away, and none may go before those out of it.
    for (std::size_t i = popups.size(); i-- > 0;) {
        if (popups[i]->Step(time, &error)) continue;
        std::fprintf(stderr, "WindowHost: popup: %s\n", error.c_str());
        HidePopups(i);
        popupsDismissed = true;
        return;
    }
}

// While a button is held the compositor tells every move to the surface it was pressed on, wherever the pointer is.
//@own: a point of the surface the pointer is told of in body points: over a popup, where that popup was asked for
Point WindowHost::Impl::PlaceOfPointer(Point to) const {
    const WaylandPopup* from = nullptr;
    for (const std::unique_ptr<WaylandPopup>& each : popups)
        if (each->Owns(over)) from = each.get();
    const Place place = PlaceNow();
    const Point local = from != nullptr ? from->ToBody(to) : Point{to.x - place.left, to.y - place.top}, moved = from != nullptr ? from->Shift() : Point{};
    const Point shown{local.x + moved.x, local.y + moved.y};
    for (std::size_t i = popups.size(); i-- > 0;) {
        if (!popups[i]->Open()) continue;
        const Rect frame = popups[i]->Frame();
        const Point in{shown.x - popups[i]->Shift().x, shown.y - popups[i]->Shift().y};
        if (in.x >= frame.x && in.y >= frame.y && in.x < frame.x + frame.width && in.y < frame.y + frame.height) return in;
    }
    return local;
}

// Wayland does not say where the window is. A popup that lands past the screen is moved by the compositor.
//@own: the monitor as if the window were in its middle, the window where it covers it
Rect WindowHost::Impl::PopupArea() const {
    const Output* on = nullptr;
    for (const std::unique_ptr<Output>& each : outputs)
        if (each->output.get() == onOutput || on == nullptr) on = each.get();
    if (on == nullptr || on->width <= 0 || on->height <= 0) return {0.0, 0.0, body.width, body.height};
    const double across = (on->turned ? on->height : on->width) / Scale(), down = (on->turned ? on->width : on->height) / Scale();
    const double width = std::max(across, body.width), height = std::max(down, body.height);
    return {std::round((body.width - width) * 0.5), std::round((body.height - height) * 0.5), width, height};
}

// A popup with text in it may have the keyboard: the caret is told in the points of whichever surface does. Between what is typed and the layout
// that follows, a field knows no caret, which is no reason to turn the input method off: only a frame (`laidOut`) says that nothing is edited.
//@own: the input method told where the text is edited, or that none is
void WindowHost::Impl::EditText(bool laidOut) {
    if (!textInput || !mapped || textInput->Surface() == nullptr) return;
    const bool taken = !popupOwners.empty() && !popupOwners.back().events.windowKeys;
    std::optional<Rect> caret = taken ? std::nullopt : callbacks.caret();
    if (!caret && !laidOut) return;
    if (caret) {
        const Place place = PlaceNow();
        Point origin{static_cast<double>(-place.left), static_cast<double>(-place.top)};
        for (const std::unique_ptr<WaylandPopup>& each : popups)
            if (each->Owns(textInput->Surface())) origin = each->ToBody({});
        caret->x -= origin.x, caret->y -= origin.y;
    }
    textInput->Edit(caret);
}

//@own: a drag over the window, in body points; the popups take none
Runtime::DropOperation WindowHost::Impl::Dropped(Runtime::DropPhase phase, const wl_surface* on, Point to, const Runtime::Transfer& carried) {
    if (on != surface.get()) return Runtime::DropOperation::None;
    const Place place = PlaceNow();
    const Point where{to.x - place.left, to.y - place.top};
    RequestFrame();
    if (const Runtime::DropOperation taken = callbacks.transfer ? callbacks.transfer(phase, where, carried) : Runtime::DropOperation::None; taken != Runtime::DropOperation::None) return taken;
    const bool taken = callbacks.drop && !carried.files.empty() && callbacks.drop(phase, where, carried.files, keyboard ? keyboard->Modifiers() : Runtime::KeyModifiers{});
    return taken ? Runtime::DropOperation::Copy : Runtime::DropOperation::None;
}

// The compositor takes the pointer, which ends the press here (wl_pointer.leave), and nothing more is told of a drag it did not begin: the
// button let go of before it was asked is told to the window, and ends the wait.
//@own: a drag out of the window, the thread's windows turned until it is over
Runtime::DropOperation WindowHost::Impl::RunDrag(const Runtime::Transfer& transfer, const DragPicture& picture) {
    using State = WaylandDataDevice::DragState;
    if (transfer.Empty() || !dataDevice || pressOver == nullptr) return Runtime::DropOperation::None;
    if (!dragIcon) dragIcon = std::make_unique<WaylandDragIcon>(gpu, display.get(), compositor.get(), viewporter.get());
    wl_surface* const icon = dragIcon->Make();
    if (!dataDevice->StartDrag(transfer, const_cast<wl_surface*>(pressOver), icon, pressSerial)) return dragIcon->Hide(), Runtime::DropOperation::None;
    std::string error;
    if (!dragIcon->Show(picture, Scale(), &error)) std::fprintf(stderr, "WindowHost: drag: %s\n", error.c_str());
    std::optional<double> until;
    TurnUntil([&] {
        const State state = dataDevice->Drag();
        if (quit || state == State::None) return true;
        const bool lost = state == State::Held && inside && pressOver == nullptr;
        if (state == State::Held && !lost) return until.reset(), false;
        if (!until) until = Now() + kDropPatience, frameAt = frameAt ? std::min(*frameAt, *until) : *until;
        if (Now() < *until) return false;
        if (lost) dataDevice->CancelDrag();
        return true;
    });
    pressed = 0, pressOver = nullptr;
    dragIcon->Hide();
    return dataDevice->DragResult();
}

//@own: private constructor of the host
WindowHost::WindowHost() : impl_(std::make_unique<Impl>()) {}

//@own: what the app made on the renderer first, then the renderer, then the window
WindowHost::~WindowHost() {
    impl_->HidePopups(0);
    if (impl_->renderer && impl_->callbacks.layersReleased) impl_->callbacks.layersReleased();
    impl_->popups.clear();
    impl_->canvas.reset();
    impl_->renderer.reset();
}

//@own: the window made and configured, not shown before Run
std::unique_ptr<WindowHost> WindowHost::Create(Size bodyPoints, const HostCallbacks& callbacks, std::string* error, std::shared_ptr<GpuDevice> gpu) {
    if (bodyPoints.width <= 0.0 || bodyPoints.height <= 0.0) {
        Fail(error, "WindowHost::Create: invalid body size");
        return nullptr;
    }
    std::unique_ptr<WindowHost> host(new WindowHost());
    Impl* const impl = host->impl_.get();
    impl->callbacks = callbacks;
    impl->body = impl->floating = {std::round(bodyPoints.width), std::round(bodyPoints.height)};
    impl->gpu = gpu ? std::move(gpu) : GpuDevice::Shared(error);
    if (!impl->gpu) return nullptr;
    Window::StateCallbacks states;
    states.notify = [impl](Window::Notification notification) { impl->Notify(notification); };
    states.shouldClose = [impl] { return !impl->callbacks.shouldClose || impl->callbacks.shouldClose(); };
    states.effect = [impl](const Window::Effect& effect) {
        if (effect.kind == Window::EffectKind::Destroy) impl->End();
    };
    impl->states = std::make_unique<Window::WindowStateMachine>(std::move(states));
    if (!impl->Connect(error) || !impl->MakeSurface(error)) return nullptr;
    impl->settings = PortalSettingsWatch::Create([impl] {
        impl->shadows = {};
        if (impl->callbacks.themeChanged) impl->callbacks.themeChanged();
        impl->RequestFrame();
    });
    if (callbacks.accessibility)
        impl->accessibility = std::make_unique<AccessibilityBridge>(AccessibilityBridge::Window{
            callbacks.accessibility, callbacks.acts, [impl] { impl->RequestFrame(); }, [impl] { return impl->body; }, [impl] { return impl->now.active; }, program_invocation_short_name});
    return host;
}

//@own: the window shown once the compositor has configured it
void WindowHost::Show() {
    Impl& impl = *impl_;
    impl.states->OrderFront(false);
    impl.orderedInFlag = impl.states->Visible();
    impl.RequestFrame();
}

//@own: the loop until the window is closed
int WindowHost::Run() {
    Show();
    return RunShown();
}

//@own: see the header
int WindowHost::RunShown() {
    TurnUntil([this] { return impl_->quit; });
    return impl_->exitCode;
}

//@own: Wayland places no window
void WindowHost::PlaceBeside(const WindowHost&, double) {}

//@own: see the header
int WindowHost::ExitCode() const { return impl_->exitCode; }

//@own: frame request, safe from any thread
void WindowHost::RequestFrame() { impl_->RequestFrame(); }

//@own: a frame asked for later
void WindowHost::RequestFrameIn(double seconds) { impl_->frameAt = Now() + seconds; }

//@own: Wayland places no window; the maximized state is what fills the screen
bool WindowHost::CanTile(Window::TilingPosition position) { return position == Window::TilingPosition::Fill; }

//@own: see CanTile
void WindowHost::Tile(Window::TilingPosition position) {
    if (CanTile(position)) impl_->Post([impl = impl_.get()] {
        if (!impl->now.maximized) impl->ToggleZoom();
    });
}

//@own: a call for the thread of Run
void WindowHost::Perform(std::function<void()> run) { impl_->Post(std::move(run)); }

//@own: xdg_popup, which every compositor with windows has
bool WindowHost::HasPopups() { return true; }

//@own: a call asked for later
void WindowHost::CallIn(double seconds, std::function<void()> run) {
    impl_->callIn = std::move(run);
    impl_->callAt = impl_->callIn ? std::optional(Now() + seconds) : std::nullopt;
}

//@own: the pointer and the keys the popups' from here
void WindowHost::BeginPopups(PopupEvents events, std::size_t base) {
    impl_->HidePopups(base);
    std::erase_if(impl_->popupOwners, [base](const Impl::PopupOwner& owner) { return owner.base >= base; });
    impl_->popupOwners.push_back({base, std::move(events), std::nullopt});
    impl_->pressed = 0, impl_->titlePress.reset();
    impl_->RequestFrame();
}

//@own: see the header
bool WindowHost::ShowPopup(std::size_t level, PopupRequest request, std::string* error) { return impl_->ShowPopup(level, std::move(request), error); }

//@own: wl_data_device's
bool WindowHost::HasDrags() { return true; }
//@own: see the header
Runtime::DropOperation WindowHost::RunDrag(const Runtime::Transfer& transfer, DragPicture picture, bool* released) {
    const Runtime::DropOperation taken = impl_->RunDrag(transfer, picture);
    if (released) *released = taken != Runtime::DropOperation::None;
    return taken;
}

//@own: see the header
bool WindowHost::UpdatePopup(std::size_t level, std::string* error) {
    return level >= impl_->popups.size() || !impl_->popups[level]->Open() || impl_->popups[level]->Update(error);
}

//@own: see the header
bool WindowHost::SetPopupEffect(std::size_t level, Point pivot, double scale, double opacity, std::string*) {
    if (level < impl_->popups.size() && impl_->popups[level]->Open()) impl_->popups[level]->SetEffect(pivot, scale, opacity);
    return true;
}

//@own: the popups from a level gone, or their fade begun
void WindowHost::ClosePopups(std::size_t level, double seconds) {
    const double now = Now();
    for (std::size_t i = impl_->popups.size(); i-- > level;)
        if (WaylandPopup& popup = *impl_->popups[i]; popup.Open()) popup.Fade(seconds, now);
}

//@own: see the header
void WindowHost::EndPopups(std::size_t base) { impl_->EndPopups(base); }

//@own: an owner's next time
void WindowHost::RequestPopupTick(double seconds, std::size_t base) {
    for (Impl::PopupOwner& owner : impl_->popupOwners)
        if (owner.base == base) owner.tickAt = seconds < 0.0 ? std::nullopt : std::optional(Now() + seconds);
}

//@own: see the header
Rect WindowHost::PopupArea() const { return impl_->PopupArea(); }

//@own: see the header
WindowRenderer* WindowHost::PopupRenderer(std::size_t level, std::string* error) { return impl_->PopupAt(level).Renderer(error); }

//@own: the destination read back, the window's corner applied as the hand-off applies it
bool WindowHost::ReadBody(Image& out, std::string* error) {
    if (!impl_->renderer) return Fail(error, "nothing was drawn yet");
    if (!impl_->renderer->ReadBack(out, error)) return false;
    if (impl_->cornerScale <= 0.0) return true;
    std::vector<float> coverage(static_cast<std::size_t>(out.width));
    for (int y = 0; y < out.height; ++y) {
        Material::BodyMaskRow(out.width, out.height, impl_->cornerScale, y, coverage.data());
        float* p = out.Pixel(0, y);
        for (int x = 0; x < out.width; ++x, p += 4)
            for (int c = 0; c < 4; ++c) p[c] *= coverage[static_cast<std::size_t>(x)];
    }
    return true;
}

//@own: a Wayland client does not see the screen
bool WindowHost::ReadScreen(const Rect&, Image&, std::string* error) const { return Fail(error, "a Wayland client does not see the screen"); }

//@own: close at once, safe from any thread
void WindowHost::Close() {
    impl_->Post([impl = impl_.get()] { impl->states->Close(false); });
}

//@own: the close button's action, safe from any thread
void WindowHost::RequestClose() {
    impl_->Post([impl = impl_.get()] { impl->states->PerformClose(false); });
}

//@own: the size the window has while the compositor leaves it to the window
void WindowHost::ResizeBody(Size bodyPoints) {
    impl_->Post([impl = impl_.get(), bodyPoints] {
        impl->floating = {std::round(bodyPoints.width), std::round(bodyPoints.height)};
        if (!impl->Free()) return;
        impl->body = impl->floating, impl->mustDraw = true;
        if (impl->callbacks.resized) impl->callbacks.resized(impl->body, impl->Scale());
    });
}

//@own: the width at once; which edge stays is the compositor's
void WindowHost::GrowBody(double width, bool) { ResizeBody({width, impl_->body.height}); }

//@own: the toplevel's title; its app id stays the program's
void WindowHost::SetTitle(const std::string& utf8) {
    xdg_toplevel_set_title(impl_->toplevel.get(), utf8.c_str());
    if (impl_->accessibility) impl_->accessibility->SetTitle(utf8);
}

//@own: the toolbar the hit test places the traffic lights by
void WindowHost::SetTitlebarToolbar(const Window::TitlebarToolbar& toolbar) { impl_->toolbar = toolbar; }

//@own: a fixed size with nothing of the host's around it
void WindowHost::SetOwnFrame(const Margins& room) {
    impl_->fixedSize = true, impl_->ownRoom = room;
    // What the compositor asked for so far was taken for the body.
    if (impl_->now.width > 0 && impl_->now.height > 0) impl_->body = impl_->WithRoom({static_cast<double>(impl_->now.width), static_cast<double>(impl_->now.height)});
}

//@own: its least and largest size are one
void WindowHost::SetFixedSize() { impl_->fixedSize = true; }
//@own: the compositor asks for the frames, and asks for none of a surface it does not show
void WindowHost::SetDrawsCovered(bool) {}
//@own: a Wayland client has no say in where its window goes
void WindowHost::Center(double) {}

//@own: Wayland gives a program no say in the order of windows
void WindowHost::OrderBelow(const WindowHost&) {}

//@own: the compositor asked to minimize; no protocol says whether it did, so the window's own state does not change
void WindowHost::Minimize() {
    impl_->Post([impl = impl_.get()] { xdg_toplevel_set_minimized(impl->toplevel.get()); });
}

//@own: nothing a Wayland client may ask for
void WindowHost::Restore() {}
//@own: the zoom, on the thread of Run
void WindowHost::ToggleZoom() {
    impl_->Post([impl = impl_.get()] { impl->ToggleZoom(); });
}
//@own: full screen, on the thread of Run
void WindowHost::ToggleFullScreen() {
    impl_->Post([impl = impl_.get()] { impl->ToggleFullScreen(); });
}

//@own: accessor
bool WindowHost::IsZoomed() const { return impl_->maximizedFlag.load(); }
//@own: accessor
bool WindowHost::IsFullScreen() const { return impl_->fullScreenFlag.load(); }
//@own: the compositor's to animate
void WindowHost::SetZoomAnimated(bool) {}
//@own: the compositor's to animate
bool WindowHost::IsAnimating() const { return false; }
//@own: the compositor's to animate
void WindowHost::SetTransformsAnimated(bool) {}
//@own: the compositor's to animate
bool WindowHost::IsTransforming() const { return false; }
//@own: never told
bool WindowHost::IsMiniaturized() const { return false; }
//@own: accessor
bool WindowHost::IsOrderedIn() const { return impl_->orderedInFlag.load(); }
//@own: accessor
bool WindowHost::IsClosed() const { return impl_->closedFlag.load(); }
//@own: accessor
std::uint64_t WindowHost::FramesPresented() const { return impl_->framesPresented.load(); }
//@own: the hand-overs traced are DirectComposition's
void WindowHost::SetFrameTrace(std::function<void(const FrameTrace&)>) {}
//@own: no transform runs here
void WindowHost::SetAnimationTrace(std::function<void(const AnimationTrace&)>) {}
//@own: no transition runs here
void WindowHost::SetSnapshotTrace(std::function<void(const SnapshotTrace&)>) {}
//@own: accessor
Size WindowHost::PresentedBodyPixels() const { return {static_cast<double>(impl_->presentedWidth.load()), static_cast<double>(impl_->presentedHeight.load())}; }
//@own: accessor
bool WindowHost::ShadowShown() const { return impl_->Framed(); }
//@own: accessor
Size WindowHost::BodyPoints() const { return impl_->body; }
//@own: accessor
double WindowHost::Scale() const { return impl_->Scale(); }

} // namespace Glassier::Platform
