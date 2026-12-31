#include "../AlertPanel.h"

#include <GlassierApp/OverlayRun.h>

#include <Glassier/Components/LayerParts.h>
#include <Glassier/Window/OverlayHost.h>
#include <Glassier/Window/Metrics.h>
#include <Glassier/Window/WindowTransform.h>

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

// Over the desktop as an overlay of the whole work area, of which the panel and its shadow show.
namespace Glassier::App {

namespace {

constexpr double kGrown = 0.1;   // of its size, on either side: the pop-in grows a fifth past it
constexpr double kStep = 0.1;    // ours: seconds between two steps at rest

//@own: whether two rectangles are the same
bool Same(const Rect& a, const Rect& b) { return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height; }

} // namespace

struct AlertWindow::Impl {
    std::unique_ptr<AlertPanel> panel;
    Render::Layer root;
    std::unique_ptr<Platform::OverlayHost> host;
    Rect covered{};
    std::optional<Point> held;        // where in the panel a drag of it began
    Window::TransformAnimation closing;
    std::optional<double> opened;
    bool popping = false, fades = false, leaves = false;   // `fades`: cancelled, its fade begun with the next frame

    bool Layers(Platform::WindowRenderer& renderer, const Platform::OverlayFrame& at, std::string* error);
    void Effect();
    void Pointer(const Platform::PointerEvent& event);
};

//@own: the window server's transform of the panel at this frame: the pop-in, or the fade of a cancelled one
void AlertWindow::Impl::Effect() {
    const Point middle{panel->frame.x + panel->frame.width * 0.5, panel->frame.y + panel->frame.height * 0.5};
    if (fades && !closing.Running()) closing.Start(Window::TransformKind::OrderOut, Window::OrderOutParameters(false), panel->now);
    if (fades) {
        const Window::TransformSample sample = closing.SampleAt(panel->now);
        host->SetEffect(middle, sample.scale, sample.scale, sample.alpha, sample.blurRadius);
        leaves = leaves || closing.FinishedAt(panel->now);
    } else if (popping) {
        const double progress = std::clamp((panel->now - *opened) / Window::PopInDuration, 0.0, 1.0), scale = progress < 1.0 ? Window::PopInScale(progress) : 1.0;
        popping = progress < 1.0;
        host->SetEffect(middle, scale, scale, progress, 0.0);
    }
}

//@own: a frame over the desktop: the owner's step, the panel, what of the overlay it is
bool AlertWindow::Impl::Layers(Platform::WindowRenderer& renderer, const Platform::OverlayFrame& at, std::string* error) {
    panel->now = at.timeSeconds;
    if (panel->options.step) panel->options.step();
    if (!opened) opened = panel->now, popping = !panel->options.reduceMotion;
    renderer.Layers().SetRoot(&root);
    Components::SetLayerFrame(root, {0.0, 0.0, at.size.width, at.size.height});
    const std::optional<Size> size = panel->Lay(at.size, at.scale, error);
    if (!size) return false;
    panel->Place(*size, at.size, at.scale);
    if (!panel->Draw(renderer, root, at.scale, at.blind, error)) return false;
    const Rect& frame = panel->frame;
    host->Take(std::vector<Platform::OverlayShape>{{frame, Components::AlertCornerRadius}});
    const double x = AlertPanel::kRoom + frame.width * kGrown, y = AlertPanel::kRoom + frame.height * kGrown;
    if (const Rect shows{frame.x - x, frame.y - y, frame.width + 2.0 * x, frame.height + 2.0 * y}; !Same(shows, covered)) covered = shows, host->Show(shows);
    Effect();
    if (leaves) host->Close();
    return true;
}

//@own: the control's under the pointer, else the panel's, which it moves
void AlertWindow::Impl::Pointer(const Platform::PointerEvent& event) {
    using Type = Platform::PointerEvent::Type;
    if (Platform::OtherButton(event) || fades) return;
    Rect& frame = panel->frame;
    if (event.type == Type::Down && !panel->Takes(event.position)) held = Point{event.position.x - frame.x, event.position.y - frame.y};
    if (!held) panel->Pointer(event);
    else if (event.type == Type::Move) frame.x = event.position.x - held->x, frame.y = event.position.y - held->y;
    else if (event.type != Type::Down) held.reset();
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

    Platform::OverlayHost::Options over;
    over.live = OverlayRun{}.StartsLive();
    over.needsDesktop = false;
    over.name = std::wstring(impl.panel->options.program.begin(), impl.panel->options.program.end());
    over.place = [](Size area, const Rect&) { return Rect{0.0, 0.0, area.width, area.height}; };
    over.shows = [](Size, const Rect&) { return Rect{}; };
    Platform::OverlayCallbacks callbacks;
    callbacks.layers = [&impl](Platform::WindowRenderer& renderer, const Platform::OverlayFrame& frame, std::string* why) { return impl.Layers(renderer, frame, why); };
    callbacks.moving = [&impl] {
        if (impl.panel->options.step) impl.panel->options.step();
        return impl.popping || impl.fades || impl.leaves || impl.panel->view->NeedsFrame();
    };
    callbacks.wake = [&impl]() -> std::optional<double> { return impl.panel->options.step ? std::optional(kStep) : impl.panel->view->NextBlink(); };
    callbacks.pointer = [&impl](const Platform::PointerEvent& event) { impl.Pointer(event); };
    callbacks.key = [&impl](Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) { return impl.fades || impl.panel->Key(key, phase, modifiers); };
    callbacks.activation = [&impl](bool active) { impl.panel->active = active; };
    callbacks.released = [&impl] { impl.panel->Release(); };
    impl.host = Platform::OverlayHost::Create(std::move(over), std::move(callbacks), error);
    return impl.host ? std::move(window) : nullptr;
}

//@own: see the header
void AlertWindow::Show(Components::AlertContent content) { impl_->panel->Show(std::move(content)); }

//@own: the end, now or after the fade
void AlertWindow::Close(bool cancelled) {
    if (impl_->fades || impl_->leaves) return;
    (cancelled && !impl_->panel->options.reduceMotion ? impl_->fades : impl_->leaves) = true;
    impl_->host->RequestFrame();
}

//@own: the host's Run
int AlertWindow::Run(std::string* error) { return impl_->host->Run(error); }

} // namespace Glassier::App
