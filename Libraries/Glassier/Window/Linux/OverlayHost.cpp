#include "DesktopLayer.h"
#include "EventLoop.h"
#include "LayerShell.h"
#include "OutputPicture.h"
#include "OverlayCalls.h"
#include "SwapchainWindow.h"
#include "WaylandDataDevice.h"
#include "WaylandHandle.h"
#include "WaylandKeyboard.h"
#include "WaylandPointer.h"

#include <Glassier/Window/OverlayHost.h>
#include <Glassier/Render/GpuSurface.h>

#include <Glassier/Render/GpuDevice.h>
#include "Render/ChangedParts.h"
#include <Glassier/Render/Context.h>
#include <Glassier/Runtime/Timing.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <exception>
#include <mutex>
#include <string_view>
#include <utility>

#include <ext-image-capture-source-v1-client-protocol.h>
#include <ext-image-copy-capture-v1-client-protocol.h>
#include <fractional-scale-v1-client-protocol.h>
#include <pointer-gestures-unstable-v1-client-protocol.h>
#include <sys/eventfd.h>
#include <unistd.h>
#include <viewporter-client-protocol.h>
#include <wayland-client.h>
#include <xdg-shell-client-protocol.h>

// The overlay is a layer surface as large as its frame, made anew each time it comes and gone while it waits. What of it shows is what is drawn
// on it, the rest is clear; what takes the pointer is its input region. The compositor keeps it over the windows, and under a program in full
// screen when it reserves an edge.
namespace Glassier::Platform {

namespace {

constexpr double kAsked = 0.1;                 // seconds at rest between two questions to a caller that does not say when
constexpr int kLargestDispatch = 64 * 65535;   // the texels a hand-off's one dispatch may have
constexpr std::size_t kParts = 6;              // the most hand-offs of a frame
constexpr std::int64_t kWaste = 16384;         // the pixels drawn again for nothing that cost less than another
constexpr double kMoved = 0.35;                // seconds the other windows are given to move away from a strip, their animation too
constexpr int kConfigures = 50;                // round trips a configure is waited for

//@own: the steady clock in seconds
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

//@own: whether a part is in another
bool Within(const Rect& a, const Rect& b) { return a.x >= b.x && a.y >= b.y && a.x + a.width <= b.x + b.width && a.y + a.height <= b.y + b.height; }

} // namespace

struct OverlayHost::Impl final : LoopSource {
    Options options;
    OverlayCallbacks callbacks;
    std::shared_ptr<GpuDevice> gpu;

    // Declared in the order they are made, so each goes before what it was made from.
    Owned<wl_display, wl_display_disconnect> display;
    Owned<wl_registry, wl_registry_destroy> registry;
    Owned<wl_compositor, wl_compositor_destroy> compositor;
    Owned<wl_shm, wl_shm_destroy> shm;
    Owned<xdg_wm_base, xdg_wm_base_destroy> shell;
    Owned<zwlr_layer_shell_v1, zwlr_layer_shell_v1_destroy> layers;
    Owned<wp_viewporter, wp_viewporter_destroy> viewporter;
    Owned<wp_fractional_scale_manager_v1, wp_fractional_scale_manager_v1_destroy> scales;
    Owned<wp_cursor_shape_manager_v1, wp_cursor_shape_manager_v1_destroy> cursors;
    Owned<zwp_pointer_gestures_v1, zwp_pointer_gestures_v1_destroy> gestures;
    Owned<wl_data_device_manager, wl_data_device_manager_destroy> dataDevices;
    Owned<ext_image_copy_capture_manager_v1, ext_image_copy_capture_manager_v1_destroy> copies;
    Owned<ext_output_image_capture_source_manager_v1, ext_output_image_capture_source_manager_v1_destroy> sources;
    struct Output {
        Impl* host = nullptr;
        std::uint32_t name = 0;
        Owned<wl_output, wl_output_destroy> output;
        int width = 0, height = 0;   // pixels, before it is turned
        bool turned = false;
        Size Pixels() const { return turned ? Size{static_cast<double>(height), static_cast<double>(width)} : Size{static_cast<double>(width), static_cast<double>(height)}; }
    };
    std::vector<std::unique_ptr<Output>> outputs;
    Owned<wl_seat, wl_seat_destroy> seat;
    std::unique_ptr<WaylandPointer> pointer;
    std::unique_ptr<WaylandKeyboard> keyboard;
    std::unique_ptr<WaylandDataDevice> dataDevice;
    std::unique_ptr<OverlayCalls> calls;

    std::unique_ptr<WindowRenderer> renderer;
    std::unique_ptr<GpuSurface> canvas;   // what the surface shows
    Render::Texture* behind = nullptr;
    std::uint32_t behindSeed = 0;
    std::vector<Render::Bounds> behindChanges;

    // The overlay's surface, while it is up.
    Owned<wl_surface, wl_surface_destroy> surface;
    Owned<wp_viewport, wp_viewport_destroy> viewport;
    Owned<wp_fractional_scale_v1, wp_fractional_scale_v1_destroy> fractional;
    Owned<zwlr_layer_surface_v1, zwlr_layer_surface_v1_destroy> layer;
    std::unique_ptr<SwapchainWindow> swapchain;
    Owned<wl_callback, wl_callback_destroy> frameCallback;   // while one is awaited, the compositor has not asked for another frame
    int toldWidth = 0, toldHeight = 0;                       // the configure's
    bool configured = false;
    wl_output* on = nullptr;

    Rect frame, displayRect;   // points: from the monitor's corner, and the monitor from the frame's
    std::uint32_t scale120 = 120;
    int width = 0, height = 0;   // the frame's pixels
    Point at{-1.0, -1.0};        // the pointer, where it was last seen

    FreeEvent wake;
    std::mutex postedMutex;
    std::vector<std::function<void()>> posted;
    std::atomic<bool> asked = true;
    bool busy = true;                    // the last turn had something to do: the next follows it
    std::optional<double> wakeAt;
    bool blind = false;                  // the system gave no picture of the desktop, and the caller does without
    bool shown = false, inside = false, pressed = false, failed = false, closing = false, waiting = false, placing = false, reading = false;
    bool focused = false;
    bool dismissed = false;              // a press came to put it away before it was there: it goes once it is
    std::string failure, lostFrame;      // why the overlay ends, and why the last frame that was not drawn was not
    std::optional<Rect> revealed;        // the part that shows, all of the frame without one
    std::optional<Rect> showed;          // the same of the picture that is on the screen; the frame when all of it, empty when none of it
    bool recut = true;                   // the canvas holds another part
    bool hitsDue = true;                 // the input region is another
    std::optional<std::vector<OverlayShape>> taken;   // what of it takes the pointer
    ScrollGesture gesture;

    //@own: device pixels per point
    double Scale() const { return scale120 / 120.0; }

    ~Impl() override;
    void Bind(wl_registry* from, std::uint32_t name, std::string_view interface, std::uint32_t version);
    void TakeSeat(std::uint32_t capabilities);
    bool Create(std::string* error);
    bool Place(std::string* error);
    bool MakeSurface(bool whole, const Rect& wanted, std::string* error);
    void DropSurface();
    bool TakeStrip(std::string* error);
    bool TakeBehind(std::string* error);
    void Show(const std::optional<Rect>& part);
    Render::Bounds Pixels(const Rect& part) const;
    void SetHits();
    void SetInteractive();
    void Focus(bool here);
    void Send(PointerEvent::Type type, Point where, int button);
    void Moved(Point to);
    bool Hit(Point point) const;
    bool Catches() const { return options.activates && callbacks.deactivated; }
    void Shape();
    void Key(std::optional<Runtime::Key> key, Runtime::KeyPhase phase, const std::string& text);
    void Summon(int what);
    void Pressed();
    void Hide();
    void Due();
    bool Draw(std::string* error);
    bool Turn(std::string* error);
    void Break(std::string why);
    void Post(std::function<void()> work);
    void Ask();
    void Work() override;
    bool Ended() const override { return closing && (!options.stays || told); }
    bool told = false;   // the caller, of the end of one that stays
    int Prepare(std::vector<pollfd>& files) override;
    void Answer(std::span<const pollfd> files) override;
};

//@own: what was made on the renderer's context first, the connection last
OverlayHost::Impl::~Impl() {
    if (renderer && callbacks.released) callbacks.released();
    if (behind != nullptr) renderer->Context().ReleaseTexture(behind);
    if (renderer) {
        std::string ignored;
        renderer->Context().Wait(&ignored);
    }
    DropSurface();
    canvas.reset(), renderer.reset();
}

//@own: the overlay ends with an error
void OverlayHost::Impl::Break(std::string why) {
    if (closing) return;
    failed = closing = true, failure = std::move(why);
}

//@own: work for the thread of Run
void OverlayHost::Impl::Post(std::function<void()> work) {
    {
        const std::lock_guard<std::mutex> lock(postedMutex);
        posted.push_back(std::move(work));
    }
    eventfd_write(wake.file, 1);
}

//@own: a frame with the next turn, from any thread
void OverlayHost::Impl::Ask() {
    if (!asked.exchange(true)) eventfd_write(wake.file, 1);
}

//@own: the globals the host uses, each at the newest version it knows
void OverlayHost::Impl::Bind(wl_registry* from, std::uint32_t name, std::string_view interface, std::uint32_t version) {
    const auto bind = [&]<class T, class D>(std::unique_ptr<T, D>& into, const wl_interface& what, std::uint32_t newest) {
        if (interface == what.name && !into) into.reset(static_cast<T*>(wl_registry_bind(from, name, &what, std::min(version, newest))));
    };
    bind(compositor, wl_compositor_interface, 6);
    bind(shm, wl_shm_interface, 1);
    bind(shell, xdg_wm_base_interface, 5);
    bind(layers, zwlr_layer_shell_v1_interface, 4);
    bind(viewporter, wp_viewporter_interface, 1);
    bind(scales, wp_fractional_scale_manager_v1_interface, 1);
    bind(cursors, wp_cursor_shape_manager_v1_interface, 1);
    bind(gestures, zwp_pointer_gestures_v1_interface, 1);
    bind(dataDevices, wl_data_device_manager_interface, 3);
    bind(copies, ext_image_copy_capture_manager_v1_interface, 1);
    bind(sources, ext_output_image_capture_source_manager_v1_interface, 1);
    if (version >= 5) bind(seat, wl_seat_interface, 9);
    if (interface != wl_output_interface.name) return;
    Output& output = *outputs.emplace_back(std::make_unique<Output>());
    output.host = this, output.name = name;
    output.output.reset(static_cast<wl_output*>(wl_registry_bind(from, name, &wl_output_interface, std::min(version, 2u))));
    static constexpr wl_output_listener told = {
        [](void* data, wl_output*, std::int32_t, std::int32_t, std::int32_t, std::int32_t, std::int32_t, const char*, const char*, std::int32_t transform) {
            static_cast<Output*>(data)->turned = (transform & 1) != 0;
        },
        [](void* data, wl_output*, std::uint32_t flags, std::int32_t width, std::int32_t height, std::int32_t) {
            if ((flags & WL_OUTPUT_MODE_CURRENT) != 0) static_cast<Output*>(data)->width = width, static_cast<Output*>(data)->height = height;
        },
        [](void* data, wl_output* which) {
            const Output& told = *static_cast<Output*>(data);
            if (told.host->on == which && told.host->layer) told.host->placing = true;
        },
        [](void*, wl_output*, std::int32_t) {},
        [](void*, wl_output*, const char*) {},
        [](void*, wl_output*, const char*) {},
    };
    wl_output_add_listener(output.output.get(), &told, &output);
}

//@own: a pointer event at a point of the overlay
void OverlayHost::Impl::Send(PointerEvent::Type type, Point where, int button) {
    if (!callbacks.pointer) return;
    callbacks.pointer({type, where, button, 1, keyboard ? keyboard->Modifiers() : Runtime::KeyModifiers{}});
    Ask();
}

//@own: whether a point is on what takes the pointer
bool OverlayHost::Impl::Hit(Point point) const {
    const auto in = [&](const Rect& r) { return point.x >= r.x && point.y >= r.y && point.x < r.x + r.width && point.y < r.y + r.height; };
    if (revealed && !in(*revealed)) return false;
    return !taken || std::ranges::any_of(*taken, [&](const OverlayShape& shape) {
        const Rect& r = shape.frame;
        const double corner = std::min({shape.corner, r.width / 2.0, r.height / 2.0});
        const double dx = std::max({r.x + corner - point.x, point.x - (r.x + r.width - corner), 0.0}), dy = std::max({r.y + corner - point.y, point.y - (r.y + r.height - corner), 0.0});
        return in(r) && dx * dx + dy * dy <= corner * corner;
    });
}

//@own: the pointer over the surface, which is the overlay's where the overlay takes it
void OverlayHost::Impl::Moved(Point to) {
    at = to;
    if (!Catches() || pressed || Hit(to)) {
        inside = true, Send(PointerEvent::Type::Move, at, 0), Shape();
        return;
    }
    pointer->SetShape(WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
    if (std::exchange(inside, false)) Send(PointerEvent::Type::Leave, {-1.0, -1.0}, 0);
}

//@own: the pointer's shape at its place
void OverlayHost::Impl::Shape() {
    using Cursor = OverlayCallbacks::Cursor;
    const Cursor shape = callbacks.cursor ? callbacks.cursor(at) : Cursor::Default;
    const bool text = shape == Cursor::Default && callbacks.overText && callbacks.overText(at);
    pointer->SetShape(shape == Cursor::ResizeUpDown      ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_NS_RESIZE
                      : shape == Cursor::ResizeLeftRight ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_EW_RESIZE
                      : text                             ? WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_TEXT
                                                         : WP_CURSOR_SHAPE_DEVICE_V1_SHAPE_DEFAULT);
}

//@own: a key told, then what it types
void OverlayHost::Impl::Key(std::optional<Runtime::Key> key, Runtime::KeyPhase phase, const std::string& text) {
    if (key && callbacks.key && callbacks.key(*key, phase, keyboard ? keyboard->Modifiers() : Runtime::KeyModifiers{})) Ask();
    if (!text.empty() && callbacks.text) callbacks.text(text), Ask();
    busy = true;
}

//@own: the seat's pointer and keyboard taken as they come, given back as they go
void OverlayHost::Impl::TakeSeat(std::uint32_t capabilities) {
    if ((capabilities & WL_SEAT_CAPABILITY_KEYBOARD) == 0) keyboard.reset();
    else if (!keyboard)
        keyboard = std::make_unique<WaylandKeyboard>(wl_seat_get_keyboard(seat.get()),
                                                     KeyboardEvents{[this](std::optional<Runtime::Key> key, Runtime::KeyPhase phase, const std::string& text) { Key(key, phase, text); }, {},
                                                                    [this](Runtime::KeyModifiers held) {
                                                                        if (callbacks.modifiers) callbacks.modifiers(held), Ask();
                                                                    },
                                                                    [this](std::uint32_t serial) {
                                                                        if (dataDevice) dataDevice->SetSerial(serial);
                                                                    },
                                                                    [this](bool here) { Focus(here); }});
    if ((capabilities & WL_SEAT_CAPABILITY_POINTER) == 0) pointer.reset();
    else if (!pointer)
        pointer = std::make_unique<WaylandPointer>(
            wl_seat_get_pointer(seat.get()), cursors.get(), gestures.get(),
            PointerEvents{[this](const wl_surface*, Point to) { Moved(to); },
                          [this] {
                              gesture.Reset();
                              if (!std::exchange(inside, false)) return;
                              // Only a drag or the surface's end takes the pointer from a button that is held.
                              if (std::exchange(pressed, false)) Send(PointerEvent::Type::Cancel, {-1.0, -1.0}, 0);
                              Send(PointerEvent::Type::Leave, {-1.0, -1.0}, 0);
                          },
                          [this](Point to) { Moved(to); },
                          [this](int button, bool down, std::uint32_t serial) {
                              if (button > 1) return;
                              if (dataDevice) dataDevice->SetSerial(serial);
                              if (!inside) {
                                  if (down) Pressed();
                                  return;
                              }
                              if (button == 0) pressed = down;
                              Send(down ? PointerEvent::Type::Down : PointerEvent::Type::Up, at, button);
                          },
                          [this](const PointerScroll& told) {
                              if (!inside) return;
                              const Runtime::KeyModifiers held = keyboard ? keyboard->Modifiers() : Runtime::KeyModifiers{};
                              for (ScrollEvent event : gesture.Of(told, held.shift)) {
                                  event.position = at, event.modifiers = held;
                                  if (callbacks.scroll) callbacks.scroll(event), Ask();
                              }
                          },
                          [this](ScrollEvent event) {
                              if (!inside) return;
                              event.position = at;
                              if (callbacks.scroll) callbacks.scroll(event), Ask();
                          }});
}

// Not on demand: that is taken back by some compositors as the layer comes, and by others when the pointer goes over a window.
//@own: what the surface asks of the keyboard, with its next commit
void OverlayHost::Impl::SetInteractive() {
    if (layer) zwlr_layer_surface_v1_set_keyboard_interactivity(layer.get(), options.activates ? ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_EXCLUSIVE : ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
}

//@own: the keyboard came, or another window took it
void OverlayHost::Impl::Focus(bool here) {
    if (std::exchange(focused, here) == here) return;
    if (callbacks.activation) callbacks.activation(here), Ask();
    if (!here && shown && options.activates && callbacks.deactivated) callbacks.deactivated(), Ask();
}

//@own: the session's compositor, the renderer, and the surface with its place unless it waits
bool OverlayHost::Impl::Create(std::string* error) {
    display.reset(wl_display_connect(nullptr));
    if (!display) return Fail(error, "no Wayland compositor answers (WAYLAND_DISPLAY)");
    registry.reset(wl_display_get_registry(display.get()));
    static constexpr wl_registry_listener globals = {
        [](void* data, wl_registry* from, std::uint32_t name, const char* interface, std::uint32_t version) { static_cast<Impl*>(data)->Bind(from, name, interface, version); },
        [](void* data, wl_registry*, std::uint32_t name) {
            auto& impl = *static_cast<Impl*>(data);
            std::erase_if(impl.outputs, [&](const std::unique_ptr<Output>& each) {
                if (each->name != name) return false;
                // The compositor closes the surface that was there: it comes on another monitor.
                if (impl.on == each->output.get()) impl.on = nullptr, impl.placing = impl.layer != nullptr;
                return true;
            });
        },
    };
    wl_registry_add_listener(registry.get(), &globals, this);
    wl_display_roundtrip(display.get());
    if (!compositor || !shm || !viewporter || !shell) return Fail(error, "the Wayland compositor lacks wl_compositor, wl_shm, xdg_wm_base or wp_viewporter");
    if (!layers) return Fail(error, "the Wayland compositor has no layers over the desktop (wlr-layer-shell)");
    static constexpr xdg_wm_base_listener alive = {[](void*, xdg_wm_base* base, std::uint32_t serial) { xdg_wm_base_pong(base, serial); }};
    xdg_wm_base_add_listener(shell.get(), &alive, this);
    if (seat) {
        if (dataDevices && callbacks.drop) {
            dataDevice = std::make_unique<WaylandDataDevice>(display.get(), dataDevices.get(), seat.get());
            dataDevice->SetDrops([this](Runtime::DropPhase phase, const wl_surface*, Point to, const Runtime::Transfer& carried) {
                if (carried.files.empty()) return Runtime::DropOperation::None;
                const bool takes = callbacks.drop(phase, to, carried.files, keyboard ? keyboard->Modifiers() : Runtime::KeyModifiers{});
                Ask();
                return takes ? Runtime::DropOperation::Copy : Runtime::DropOperation::None;
            });
        }
        static constexpr wl_seat_listener seats = {
            [](void* data, wl_seat*, std::uint32_t capabilities) { static_cast<Impl*>(data)->TakeSeat(capabilities); },
            [](void*, wl_seat*, const char*) {},
        };
        wl_seat_add_listener(seat.get(), &seats, this);
    }
    wl_display_roundtrip(display.get());
    calls = OverlayCalls::Listen(options.name);
    waiting = options.stays || options.shortcut.has_value();
    if (options.shortcut && !calls) return Fail(error, "nothing could summon this overlay: another has its name, or there is no XDG_RUNTIME_DIR");
    gpu = GpuDevice::Shared(error);
    if (!gpu) return false;
    renderer = WindowRenderer::Create(gpu, error);
    return renderer && (waiting || Place(error));
}

//@own: the pixels a part of the frame touches
Render::Bounds OverlayHost::Impl::Pixels(const Rect& part) const {
    const double scale = Scale();
    const int left = std::clamp(static_cast<int>(std::floor(part.x * scale)), 0, width), top = std::clamp(static_cast<int>(std::floor(part.y * scale)), 0, height);
    const int right = std::clamp(static_cast<int>(std::ceil((part.x + part.width) * scale)), left, width), bottom = std::clamp(static_cast<int>(std::ceil((part.y + part.height) * scale)), top, height);
    return {left, top, right - left, bottom - top};
}

//@own: the surface gone, with what was made on it
void OverlayHost::Impl::DropSurface() {
    frameCallback.reset(), swapchain.reset(), layer.reset(), fractional.reset(), viewport.reset(), surface.reset();
    configured = false, showed.reset(), shown = inside = pressed = false;
    // The compositor tells nothing of a surface that is gone.
    focused = false;
}

//@own: the layer surface asked for at its place, and its first configure
bool OverlayHost::Impl::MakeSurface(bool whole, const Rect& wanted, std::string* error) {
    surface.reset(wl_compositor_create_surface(compositor.get()));
    viewport.reset(wp_viewporter_get_viewport(viewporter.get(), surface.get()));
    if (scales) {
        fractional.reset(wp_fractional_scale_manager_v1_get_fractional_scale(scales.get(), surface.get()));
        static constexpr wp_fractional_scale_v1_listener preferred = {[](void* data, wp_fractional_scale_v1*, std::uint32_t scale) {
            auto& impl = *static_cast<Impl*>(data);
            if (scale != 0 && scale != impl.scale120) impl.placing = true;
        }};
        wp_fractional_scale_v1_add_listener(fractional.get(), &preferred, this);
    }
    const std::string name = std::filesystem::path(options.name).string();
    const bool reserves = options.reserves > 0.0;
    layer.reset(zwlr_layer_shell_v1_get_layer_surface(layers.get(), surface.get(), on, reserves ? ZWLR_LAYER_SHELL_V1_LAYER_TOP : ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, name.c_str()));
    static constexpr zwlr_layer_surface_v1_listener told = {
        [](void* data, zwlr_layer_surface_v1* of, std::uint32_t serial, std::uint32_t wide, std::uint32_t high) {
            auto& impl = *static_cast<Impl*>(data);
            zwlr_layer_surface_v1_ack_configure(of, serial);
            const bool first = !std::exchange(impl.configured, true);
            const int w = static_cast<int>(wide), h = static_cast<int>(high);
            if (!first && (w != impl.toldWidth || h != impl.toldHeight)) impl.placing = true;
            impl.toldWidth = w, impl.toldHeight = h;
        },
        [](void* data, zwlr_layer_surface_v1*) {
            auto& impl = *static_cast<Impl*>(data);
            impl.placing = true, impl.on = nullptr;
        },
    };
    zwlr_layer_surface_v1_add_listener(layer.get(), &told, this);
    constexpr std::uint32_t kTop = ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP, kLeft = ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT, kRight = ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT;
    const auto across = static_cast<std::uint32_t>(wanted.width), down = static_cast<std::uint32_t>(wanted.height);
    if (reserves) {
        // From the edge its strip is taken of, all along it.
        zwlr_layer_surface_v1_set_anchor(layer.get(), kTop | kLeft | kRight);
        zwlr_layer_surface_v1_set_size(layer.get(), 0, down);
        zwlr_layer_surface_v1_set_exclusive_zone(layer.get(), static_cast<int>(std::lround(options.reserves)));
    } else if (whole) {
        zwlr_layer_surface_v1_set_anchor(layer.get(), kTop | kLeft | kRight | ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM);
        zwlr_layer_surface_v1_set_exclusive_zone(layer.get(), -1);
    } else {
        // From the monitor's corner, whatever the panels take.
        zwlr_layer_surface_v1_set_anchor(layer.get(), kTop | kLeft);
        zwlr_layer_surface_v1_set_size(layer.get(), across, down);
        zwlr_layer_surface_v1_set_margin(layer.get(), static_cast<int>(wanted.y), 0, 0, static_cast<int>(wanted.x));
        zwlr_layer_surface_v1_set_exclusive_zone(layer.get(), -1);
    }
    SetInteractive();
    wl_surface_commit(surface.get());
    for (int tries = 0; !configured && tries < kConfigures; ++tries)
        if (wl_display_roundtrip(display.get()) < 0) return Fail(error, std::string("the Wayland connection failed: ") + std::strerror(wl_display_get_error(display.get())));
    if (!configured) return Fail(error, "the compositor configured no layer over the desktop");
    frame.width = toldWidth > 0 ? toldWidth : wanted.width, frame.height = toldHeight > 0 ? toldHeight : wanted.height;
    return true;
}

//@own: the overlay where the caller places it on the monitor in use, or on its own when it is placed again, and what is as large as it
bool OverlayHost::Impl::Place(std::string* error) {
    placing = false;
    DropSurface();
    DesktopPlace place;
    if (!FindDesktopPlace({display.get(), compositor.get(), shm.get(), viewporter.get(), scales.get(), shell.get(), layers.get()}, on, &place, error)) return false;
    const Output* monitor = nullptr;
    for (const std::unique_ptr<Output>& each : outputs)
        if (each->output.get() == place.output || monitor == nullptr) monitor = each.get();
    if (monitor == nullptr) return Fail(error, "the desktop has no monitor");
    on = monitor->output.get(), scale120 = place.scale120;
    const Size pixels = monitor->Pixels(), points{std::round(pixels.width / Scale()), std::round(pixels.height / Scale())};
    const Rect monitorRect{-place.workAt.x, -place.workAt.y, points.width, points.height};   // from the work area's corner
    Rect wanted = options.place(place.workArea, monitorRect);
    // One that takes a strip begins under those the other panels have.
    if (options.reserves > 0.0) wanted = {monitorRect.x, 0.0, points.width, std::min(wanted.height, points.height - place.workAt.y)};
    const double left = std::max(std::round(wanted.x), monitorRect.x), top = std::max(std::round(wanted.y), monitorRect.y);
    const double right = std::min(std::round(wanted.x + wanted.width), monitorRect.x + points.width), bottom = std::min(std::round(wanted.y + wanted.height), monitorRect.y + points.height);
    if (right <= left || bottom <= top) return Fail(error, "OverlayHost: the frame is not on the monitor");
    frame = {left - monitorRect.x, top - monitorRect.y, right - left, bottom - top};
    const bool whole = frame.x == 0.0 && frame.y == 0.0 && frame.width == points.width && frame.height == points.height;
    if (!MakeSurface(whole, frame, error)) return false;
    placing = false;   // what the configure said is in the frame
    displayRect = {-frame.x, -frame.y, points.width, points.height};
    const int before[] = {width, height};
    width = static_cast<int>(std::lround(frame.width * Scale())), height = static_cast<int>(std::lround(frame.height * Scale()));
    renderer->SetDeviceScale(Scale());
    if (before[0] != width || before[1] != height) {
        if (!renderer->Resize(width, height, error)) return false;
        if (behind != nullptr) {
            if (!renderer->Context().Wait(error)) return false;
            renderer->Context().ReleaseTexture(std::exchange(behind, nullptr));
        }
        Render::TextureDescription description;
        description.width = width, description.height = height;
        behind = renderer->Context().CreateTexture(description, error), behindSeed = 0;
        if (behind == nullptr) return false;
        canvas.reset();
        canvas = GpuSurface::Create(gpu, width, height, error, GpuSurface::Kind::Screen);
        if (!canvas) return false;
    }
    swapchain = SwapchainWindow::Create(gpu, display.get(), surface.get(), error);
    if (!swapchain) return false;
    showed = Rect{};
    revealed = options.shows ? std::optional(options.shows(place.workArea, monitorRect)) : std::nullopt;
    recut = hitsDue = true;
    blind = false;
    renderer->Invalidate();
    if (options.reserves > 0.0 && !TakeStrip(error)) return false;
    if (!TakeBehind(error)) return false;
    Ask();
    return true;
}

// The windows move away from the strip once the surface is there, and the picture is to have what lies under it then.
//@own: the surface there with nothing on it until the other windows have moved
bool OverlayHost::Impl::TakeStrip(std::string* error) {
    const Owned<wl_buffer, wl_buffer_destroy> nothing(ClearPixel(shm.get()));
    if (!nothing) return true;
    const Owned<wl_region, wl_region_destroy> untouched(wl_compositor_create_region(compositor.get()));
    wl_surface_set_input_region(surface.get(), untouched.get());
    wp_viewport_set_destination(viewport.get(), static_cast<int>(frame.width), static_cast<int>(frame.height));
    wl_surface_attach(surface.get(), nothing.get(), 0, 0);
    wl_surface_damage_buffer(surface.get(), 0, 0, 1, 1);
    wl_surface_commit(surface.get());
    for (const double until = Now() + kMoved; Now() < until;) {
        if (wl_display_roundtrip(display.get()) < 0) return Fail(error, "the Wayland connection failed");
        usleep(20'000);
    }
    return true;
}

// What the overlay shows is in the picture, and is not behind it: there the picture from before it came stays.
//@own: the desktop as it is now, wherever the overlay does not show on it
bool OverlayHost::Impl::TakeBehind(std::string* error) {
    if (blind) return true;
    Timing::Scope timing("overlay.behind");
    OutputPicture picture;
    if (!TakeOutputPicture({display.get(), shm.get(), copies.get(), sources.get()}, on, &picture, error)) {
        // One that shows already goes on over what it has.
        if (shown) return true;
        return blind = !options.needsDesktop;
    }
    const int x = static_cast<int>(std::lround(frame.x * Scale())), y = static_cast<int>(std::lround(frame.y * Scale()));
    const auto rows = [&](const Render::Bounds& part) {
        std::vector<std::byte> out(static_cast<std::size_t>(part.w) * static_cast<std::size_t>(part.h) * 4);
        for (int row = 0; row < part.h; ++row) {
            const int from = std::min(y + part.y + row, picture.height - 1), first = std::min(x + part.x, picture.width - 1), count = std::min(part.w, picture.width - first);
            std::memcpy(out.data() + static_cast<std::size_t>(row) * static_cast<std::size_t>(part.w) * 4,
                        picture.texels.data() + (static_cast<std::size_t>(from) * static_cast<std::size_t>(picture.width) + static_cast<std::size_t>(first)) * 4, static_cast<std::size_t>(count) * 4);
        }
        return out;
    };
    const Render::Bounds all{0, 0, width, height};
    const Render::Bounds mine = showed ? Pixels(*showed) : all;
    if (behindSeed == 0 || mine.w <= 0 || mine.h <= 0) {
        behindChanges = {all};
        return renderer->Context().UpdateTexture(behind, rows(all), ++behindSeed, error);
    }
    for (const Render::Bounds& part : {Render::Bounds{0, 0, width, mine.y}, Render::Bounds{0, mine.y + mine.h, width, height - mine.y - mine.h}, Render::Bounds{0, mine.y, mine.x, mine.h},
                                       Render::Bounds{mine.x + mine.w, mine.y, width - mine.x - mine.w, mine.h}}) {
        if (part.w <= 0 || part.h <= 0) continue;
        if (!renderer->Context().UpdateTextureRegion(behind, part, rows(part), ++behindSeed, error)) return false;
        behindChanges.push_back(part);
    }
    return true;
}

//@own: what shows from the next frame on; a wider part comes with what lies behind it now
void OverlayHost::Impl::Show(const std::optional<Rect>& part) {
    const Rect all{0.0, 0.0, frame.width, frame.height}, now = revealed.value_or(all), next = part.value_or(all);
    if (now.x == next.x && now.y == next.y && now.width == next.width && now.height == next.height) return;
    const bool wider = next.width > 0.0 && next.height > 0.0 && (now.width <= 0.0 || now.height <= 0.0 || !Within(next, now));
    revealed = part, recut = hitsDue = true;
    std::string error;
    if (wider && shown && !TakeBehind(&error)) Break(std::move(error));
}

// One that has the keyboard goes when a window is pressed, which the compositor tells nobody: it takes the presses beside it too, and they are
// lost to the window (seam OverlayPressOutside).
//@own: the shapes that take the pointer, in the part that shows, a round one by its rows
void OverlayHost::Impl::SetHits() {
    if (Catches()) return wl_surface_set_input_region(surface.get(), nullptr);
    const Owned<wl_region, wl_region_destroy> region(wl_compositor_create_region(compositor.get()));
    const Rect all{0.0, 0.0, frame.width, frame.height}, part = revealed.value_or(all);
    const auto add = [&](double left, double top, double right, double bottom) {
        const int x = static_cast<int>(std::floor(std::max({left, part.x, 0.0}))), y = static_cast<int>(std::floor(std::max({top, part.y, 0.0})));
        const int w = static_cast<int>(std::ceil(std::min({right, part.x + part.width, all.width}))) - x, h = static_cast<int>(std::ceil(std::min({bottom, part.y + part.height, all.height}))) - y;
        if (w > 0 && h > 0) wl_region_add(region.get(), x, y, w, h);
    };
    const std::vector<OverlayShape> whole{{part, 0.0}};
    for (const OverlayShape& shape : taken ? *taken : whole) {
        const Rect& r = shape.frame;
        const double corner = std::min({shape.corner, r.width / 2.0, r.height / 2.0});
        const int rows = static_cast<int>(std::floor(corner));
        for (int row = 0; row < rows; ++row) {
            const double rise = corner - row - 0.5, in = corner - std::sqrt(std::max(corner * corner - rise * rise, 0.0));
            add(r.x + in, r.y + row, r.x + r.width - in, r.y + row + 1.0);
            add(r.x + in, r.y + r.height - row - 1.0, r.x + r.width - in, r.y + r.height - row);
        }
        add(r.x, r.y + rows, r.x + r.width, r.y + r.height - rows);
    }
    wl_surface_set_input_region(surface.get(), region.get());
}

//@own: the layers brought to the frame, drawn, and what changed of the part that shows put on the surface
bool OverlayHost::Impl::Draw(std::string* error) {
    Timing::Scope timing("overlay.draw");
    const std::vector<Render::Bounds> changes = std::exchange(behindChanges, {});
    const OverlayFrame now{{frame.width, frame.height}, Scale(), Now(), displayRect, at, behind, width, height, changes, blind, true};
    {
        Timing::Scope making("overlay.layers");
        if (!callbacks.layers(*renderer, now, error)) return false;
    }
    if (closing) return true;
    // What the caller asked to show meanwhile may have a newer picture behind it, which the next frame is told of.
    WindowRenderer::Drawn drawn;
    renderer->SetUnder(blind ? nullptr : behind, changes, false);
    if (!renderer->Draw(now.timeSeconds, &drawn, error)) return false;
    const Rect all{0.0, 0.0, frame.width, frame.height};
    const Render::Bounds shows = Pixels(revealed.value_or(all));
    std::vector<Render::Bounds> parts;
    const bool cut = std::exchange(recut, false);
    if (cut) {
        const auto clear = [&](VkCommandBuffer commands) {
            const VkClearColorValue nothing{};
            const VkImageSubresourceRange image{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(commands, canvas->Image(), VK_IMAGE_LAYOUT_GENERAL, &nothing, 1, &image);
            VkMemoryBarrier2 settled{};
            settled.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
            settled.srcStageMask = settled.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            settled.srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT, settled.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
            VkDependencyInfo dependency{};
            dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            dependency.memoryBarrierCount = 1, dependency.pMemoryBarriers = &settled;
            vkCmdPipelineBarrier2(commands, &dependency);
        };
        if (!canvas->Render(clear, error)) return false;
        parts = {shows};
    } else {
        drawn.parts.Intersect(shows);
        parts = Render::JoinedParts({drawn.parts.Rects().begin(), drawn.parts.Rects().end()}, kWaste, kParts);
    }
    bool put = cut || !shown;
    for (const Render::Bounds& part : parts) {
        if (part.w <= 0 || part.h <= 0) continue;
        put = true;
        const int rows = std::max(1, kLargestDispatch / part.w);
        for (int y = 0; y < part.h; y += rows) {
            const Render::Bounds band{part.x, part.y + y, part.w, std::min(rows, part.h - y)};
            if (!renderer->HandOffAt(-1, band, *canvas, band.x, band.y, error)) return false;
        }
    }
    const bool hits = std::exchange(hitsDue, false);
    if (hits) SetHits();
    // The compositor paces the next frame, whether or not this one changed anything.
    frameCallback.reset(wl_surface_frame(surface.get()));
    static constexpr wl_callback_listener next = {[](void* data, wl_callback*, std::uint32_t) { static_cast<Impl*>(data)->frameCallback.reset(); }};
    wl_callback_add_listener(frameCallback.get(), &next, this);
    if (!put) {
        wl_surface_commit(surface.get());
        return true;
    }
    wp_viewport_set_destination(viewport.get(), static_cast<int>(frame.width), static_cast<int>(frame.height));
    if (!swapchain->Show(*canvas, error)) return false;
    showed = revealed.value_or(all);
    return true;
}

//@own: one turn at the compositor's pace: a frame when the caller or a request wants one
bool OverlayHost::Impl::Turn(std::string* error) {
    const bool moves = callbacks.moving && callbacks.moving();
    if (!asked.exchange(false) && !moves && behindChanges.empty() && !recut && !hitsDue && shown) {
        busy = false;
        const std::optional<double> rest = callbacks.wake ? callbacks.wake() : callbacks.moving ? std::optional(kAsked) : std::nullopt;
        wakeAt = rest ? std::optional(Now() + std::max(*rest, 0.001)) : std::nullopt;
        return true;
    }
    bool drawn = false;
    try {
        drawn = Draw(error);
    } catch (const std::exception& e) {
        Fail(error, e.what());
    }
    if (!drawn) {
        // What it shows stands, and the next frame is drawn and handed over whole.
        if (!shown || gpu->Lost()) return false;
        renderer->Invalidate(), recut = true;
        const std::string why = error != nullptr ? *error : std::string();
        if (std::exchange(lostFrame, why) == why) return true;
        std::fprintf(stderr, "OverlayHost: a frame was not drawn: %s\n", why.c_str());
        if (callbacks.frameLost) callbacks.frameLost(why);
        return true;
    }
    if (std::exchange(shown, true)) return true;
    if (std::exchange(dismissed, false) && callbacks.deactivated) callbacks.deactivated(), Ask();
    return true;
}

//@own: an overlay that waits put on the monitor in use, its frames begun; the caller is told of the call either way
void OverlayHost::Impl::Summon(int what) {
    const bool was = std::exchange(waiting, false);
    std::string error;
    if (was) {
        on = nullptr;
        if (!Place(&error)) return Break(std::move(error));
    }
    if (what != 0 && callbacks.asked) callbacks.asked(was, what);
    else if (callbacks.summoned) callbacks.summoned(was);
    Ask();
}

//@own: a press outside that the compositor does not tell of
void OverlayHost::Impl::Pressed() {
    if (!shown) dismissed = !waiting;
    else if (callbacks.deactivated) callbacks.deactivated(), Ask();
}

//@own: back to waiting
void OverlayHost::Impl::Hide() {
    if (std::exchange(waiting, true)) return;
    dismissed = false;
    DropSurface();
}

//@own: what is due; the end of an overlay no Run waits for is told once
void OverlayHost::Impl::Work() {
    Due();
    if (!options.stays || !closing || std::exchange(told, true)) return;
    DropSurface();
    if (callbacks.ended) callbacks.ended(failure);
}

//@own: what was posted, what is due, and a turn when the compositor wants one
void OverlayHost::Impl::Due() {
    if (wl_display_dispatch_pending(display.get()) < 0) return Break("the Wayland connection failed");
    std::vector<std::function<void()>> work;
    {
        const std::lock_guard<std::mutex> lock(postedMutex);
        work.swap(posted);
    }
    for (const std::function<void()>& each : work) each();
    while (const std::optional<OverlayCall> call = calls ? calls->Next() : std::nullopt) {
        if (call->kind == OverlayCall::Kind::Summon) Summon(call->what);
        else if (call->kind == OverlayCall::Kind::Dismiss) closing = true;
        else Pressed();
    }
    const double time = Now();
    if (keyboard) keyboard->Repeat(time);
    if (closing || waiting) return;
    std::string error;
    if (placing && !Place(&error)) return Break(std::move(error));
    if (wakeAt && *wakeAt <= time) wakeAt.reset(), busy = true;
    if ((busy || asked) && !frameCallback) {
        busy = true, wakeAt.reset();
        if (!Turn(&error)) Break(std::move(error));
    }
}

//@own: the connection made ready to be read, and the time of what is due next
int OverlayHost::Impl::Prepare(std::vector<pollfd>& files) {
    reading = false;
    while (wl_display_prepare_read(display.get()) != 0)
        if (wl_display_dispatch_pending(display.get()) < 0) return Break("the Wayland connection failed"), 0;
    reading = true;
    const bool full = wl_display_flush(display.get()) < 0 && errno == EAGAIN;
    files.push_back({wl_display_get_fd(display.get()), static_cast<short>(full ? POLLIN | POLLOUT : POLLIN), 0});
    files.push_back({wake.file, POLLIN, 0});
    files.push_back({calls ? calls->Descriptor() : -1, POLLIN, 0});
    files.push_back({dataDevice ? dataDevice->Descriptor() : -1, POLLIN, 0});
    if (closing || (!waiting && (placing || ((busy || asked) && !frameCallback)))) return 0;
    std::optional<double> next = keyboard ? keyboard->NextRepeat() : std::nullopt;
    if (!waiting && !busy && wakeAt) next = next ? std::min(*next, *wakeAt) : *wakeAt;
    return next ? static_cast<int>(std::clamp(std::ceil((*next - Now()) * 1000.0), 0.0, 86400000.0)) : -1;
}

//@own: what came on the connection and the wakes
void OverlayHost::Impl::Answer(std::span<const pollfd> files) {
    if (!reading) return;
    if ((files[0].revents & (POLLIN | POLLERR | POLLHUP)) != 0) {
        if (wl_display_read_events(display.get()) < 0) return Break("the Wayland connection failed");
    } else {
        wl_display_cancel_read(display.get());
    }
    if (files[1].revents != 0) {
        eventfd_t told = 0;
        eventfd_read(wake.file, &told);
    }
    if (files[3].revents != 0) dataDevice->ReadDrag();
    if (wl_display_dispatch_pending(display.get()) < 0) Break("the Wayland connection failed");
}

//@own: defined where Impl is complete
OverlayHost::OverlayHost() : impl_(std::make_unique<Impl>()) {}

//@own: the surface goes with it
OverlayHost::~OverlayHost() = default;

//@own: an overlay that does not show yet
std::unique_ptr<OverlayHost> OverlayHost::Create(Options options, OverlayCallbacks callbacks, std::string* error) {
    std::unique_ptr<OverlayHost> host(new OverlayHost());
    host->impl_->options = std::move(options), host->impl_->callbacks = std::move(callbacks);
    return host->impl_->Create(error) ? std::move(host) : nullptr;
}

//@own: a frame with the next turn
void OverlayHost::RequestFrame() { impl_->Ask(); }

//@own: what lies behind is the picture of its moment either way
void OverlayHost::SetLive(bool live) { impl_->options.live = live; }

//@own: where the pointer was last over the overlay: Wayland tells nothing of it elsewhere
Point OverlayHost::Mouse() const { return impl_->at; }

//@own: what lies behind is followed nowhere, so how far it counts says nothing
void OverlayHost::Show(std::optional<Rect> part, double) {
    impl_->Show(part);
    RequestFrame();
}

//@own: the input region of the next frame
void OverlayHost::Take(std::optional<std::vector<OverlayShape>> shapes) {
    const auto same = [](const OverlayShape& a, const OverlayShape& b) {
        return a.frame.x == b.frame.x && a.frame.y == b.frame.y && a.frame.width == b.frame.width && a.frame.height == b.frame.height && a.corner == b.corner;
    };
    std::optional<std::vector<OverlayShape>>& now = impl_->taken;
    if (now.has_value() == shapes.has_value() && (!now || std::ranges::equal(*now, *shapes, same))) return;
    now = std::move(shapes);
    impl_->hitsDue = true;
}

//@own: the keyboard asked of the compositor from now on
void OverlayHost::TakeFocus() {
    if (std::exchange(impl_->options.activates, true) && impl_->focused) return;
    impl_->SetInteractive(), impl_->hitsDue = true, RequestFrame();
    if (impl_->shown) wl_surface_commit(impl_->surface.get());
}

//@own: the keyboard let go of, which the compositor gives to the window in front
void OverlayHost::GiveFocusBack(bool) {
    if (!std::exchange(impl_->options.activates, false)) return;
    impl_->SetInteractive(), impl_->hitsDue = true, RequestFrame();
    if (impl_->shown) wl_surface_commit(impl_->surface.get());
}

//@own: the loop's end, or the overlay hidden when it stays
void OverlayHost::Close() {
    impl_->Post([impl = impl_.get()] {
        if (impl->options.stays || impl->options.shortcut) impl->Hide();
        else impl->closing = true;
    });
}

//@own: as a call from another process brings it
void OverlayHost::Bring(std::optional<Rect>) {
    impl_->Post([impl = impl_.get()] {
        if (!impl->closing) impl->Summon(0);
    });
}

//@own: see the header
std::optional<Rect> OverlayHost::Beside() const { return std::nullopt; }

//@own: see the header
bool OverlayHost::Summon(const std::wstring& name, int what) { return OverlayCalls::Tell(name, {OverlayCall::Kind::Summon, what}); }

//@own: see the header
bool OverlayHost::Dismiss(const std::wstring& name) { return OverlayCalls::Tell(name, {OverlayCall::Kind::Dismiss, 0}); }

//@own: see the header
bool OverlayHost::PressedOutside(const std::wstring& name) { return OverlayCalls::Tell(name, {OverlayCall::Kind::PressedOutside, 0}); }

//@own: the thread's loop until the overlay ends
int OverlayHost::Run(std::string* error) {
    TurnUntil([this] { return impl_->closing; });
    impl_->DropSurface();
    wl_display_flush(impl_->display.get());
    if (impl_->failed && error != nullptr) *error = impl_->failure;
    return impl_->failed ? 1 : 0;
}

} // namespace Glassier::Platform
