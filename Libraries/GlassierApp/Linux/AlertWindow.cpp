#include "../AlertPanel.h"

#include <Glassier/Components/LayerParts.h>
#include <Glassier/Window/WindowHost.h>

#include <cmath>
#include <optional>
#include <utility>

// A window of its own: a Wayland program places nothing on the screen and sees none of it, so the panel is as large as its window, whose place,
// coming and going are the compositor's, and its glass stands on the window's colour.
namespace Glassier::App {

namespace {

constexpr double kStep = 0.1;   // ours: seconds between two steps
// Past the panel on every side, for its shadow: AlertPanel::kRoom at least, and a whole number of pixels at every scale in 120ths.
constexpr double kAround = 120.0;
static_assert(kAround >= AlertPanel::kRoom);
constexpr Size kMost{1000.0, 1000.0};   // what the content is laid out in; it is as large as it is

} // namespace

struct AlertWindow::Impl {
    std::unique_ptr<AlertPanel> panel;
    Render::Layer root;
    std::unique_ptr<Platform::WindowHost> host;

    //@own: the owner's step, then the next one's time
    void Step() {
        if (!panel->options.step) return;
        panel->options.step();
        host->CallIn(kStep, [this] { Step(); });
    }
    std::optional<Size> Body(double scale, std::string* error);
    Platform::HostCallbacks Callbacks();
};

//@own: the window's body for the content as it is now
std::optional<Size> AlertWindow::Impl::Body(double scale, std::string* error) {
    const std::optional<Size> size = panel->Lay(kMost, scale, error);
    if (!size) return std::nullopt;
    panel->frame = {kAround, kAround, size->width, size->height};
    return Size{std::ceil(size->width) + 2.0 * kAround, std::ceil(size->height) + 2.0 * kAround};
}

//@own: what the host asks, answered
Platform::HostCallbacks AlertWindow::Impl::Callbacks() {
    Platform::HostCallbacks callbacks;
    callbacks.layers = [this](const Platform::FrameRequest& at, Platform::WindowRenderer& renderer, std::string* error) {
        panel->now = at.timeSeconds, panel->active = at.active;
        const std::optional<Size> body = Body(at.scale, error);
        if (!body) return false;
        const Size is{at.bodyWidthPx / at.scale, at.bodyHeightPx / at.scale};
        // The window follows its content; the frame at the new size comes after this one.
        if (const Size has = host->BodyPoints(); has.width != body->width || has.height != body->height) host->ResizeBody(*body);
        renderer.Layers().SetRoot(&root);
        Components::SetLayerFrame(root, {0.0, 0.0, is.width, is.height});
        if (!panel->Draw(renderer, root, at.scale, true, error)) return false;
        if (panel->view->NeedsFrame()) host->RequestFrame();
        else if (const std::optional<double> blink = panel->view->NextBlink()) host->RequestFrameIn(*blink);
        return true;
    };
    callbacks.layersReleased = [this] { panel->Release(); };
    callbacks.pointer = [this](const Platform::PointerEvent& event) {
        if (Platform::OtherButton(event)) return;
        panel->Pointer(event);
        host->RequestFrame();
    };
    callbacks.takesPointer = [this](Point at) { return panel->Takes(at); };
    callbacks.key = [this](Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) { return panel->Key(key, phase, modifiers); };
    callbacks.activation = [this](bool) {
        if (host) host->RequestFrame();
    };
    return callbacks;
}

//@own: defined where Impl is complete
AlertWindow::AlertWindow() : impl_(std::make_unique<Impl>()) {}

//@own: the window goes before what it draws
AlertWindow::~AlertWindow() { impl_->host.reset(); }

//@own: the window, hidden until Run
std::unique_ptr<AlertWindow> AlertWindow::Create(Options options, Components::AlertContent content, std::string* error) {
    std::unique_ptr<AlertWindow> window(new AlertWindow());
    Impl& impl = *window->impl_;
    impl.panel = std::make_unique<AlertPanel>(std::move(options), std::move(content));
    const std::optional<Size> body = impl.Body(1.0, error);
    if (!body || !(impl.host = Platform::WindowHost::Create(*body, impl.Callbacks(), error))) return nullptr;
    impl.host->SetTitle(impl.panel->options.program);
    impl.host->SetOwnFrame({kAround, kAround, kAround, kAround});
    return window;
}

//@own: see the header
void AlertWindow::Show(Components::AlertContent content) {
    impl_->panel->Show(std::move(content));
    impl_->host->RequestFrame();
}

//@own: at once either way: the fade is the compositor's
void AlertWindow::Close(bool) { impl_->host->Close(); }

//@own: the host's Run, the steps beside it
int AlertWindow::Run(std::string* error) {
    impl_->Step();
    const int code = impl_->host->Run();
    if (code != 0 && error != nullptr && error->empty()) *error = "a frame of the alert failed";
    return code;
}

} // namespace Glassier::App
