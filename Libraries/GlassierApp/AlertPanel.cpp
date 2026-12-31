#include "AlertPanel.h"

#include <Glassier/Components/LayerParts.h>
#include <Glassier/Window/Metrics.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace Glassier::App {

namespace {

constexpr const char* kPanel = "alert";

// The content under a State its window writes.
struct Page {
    std::shared_ptr<std::unique_ptr<AlertPanel::Shown>> written;
    AlertPanel::Shown content;
    //@own: the alert, and the State handed out
    Runtime::Element body() {
        *written = std::make_unique<AlertPanel::Shown>(content);
        return Components::Alert(*content).Id(kPanel);
    }
};

} // namespace

//@own: what it is shown with
AlertPanel::AlertPanel(AlertWindow::Options with, Components::AlertContent first) : options(std::move(with)), content(std::move(first)) {
    view = std::make_unique<Components::HostingView>(Runtime::Element(Page{written_, content}));
}

//@own: the State written, once the first layout has made it
void AlertPanel::Show(Components::AlertContent next) {
    content = next;
    if (*written_) (*written_)->Set(std::move(next));
}

//@own: see the header
std::optional<Size> AlertPanel::Lay(Size room, double scale, std::string* error) {
    if (!measure_) measure_ = Components::MakeSystemLabelMeasure(options.font, error, options.assets);
    if (!measure_) return std::nullopt;
    Components::HostingEnvironment environment;
    environment.appearance = options.appearance, environment.appearsActive = active, environment.displayScale = scale, environment.measure = measure_;
    view->Layout(room, environment);
    const Rect laid = view->Frames()[kPanel];
    return Size{laid.width, laid.height};
}

// Centred as -[NSWindow center] does.
//@re D AppKit -[NSWindow center]
void AlertPanel::Place(Size size, Size room, double scale) {
    if (frame.width <= 0.0) {
        const double free = room.height - size.height;
        frame = {std::round((room.width - size.width) * 0.5), std::max(0.0, free - std::min(std::round(free * 0.25 * 3.0), free)), size.width, size.height};
    } else if (frame.width != size.width || frame.height != size.height) {
        frame = {frame.x + (frame.width - size.width) * 0.5, frame.y, size.width, size.height};
    }
    const auto within = [scale](double at, double most) { return std::round(std::clamp(at, 0.0, std::max(0.0, most)) * scale) / scale; };
    frame.x = within(frame.x, room.width - frame.width), frame.y = within(frame.y, room.height - frame.height);
}

//@own: the panel as large as its content, its glass under it
bool AlertPanel::Draw(Platform::WindowRenderer& renderer, Render::Layer& parent, double scale, bool blind, std::string* error) {
    if (!view->PrepareLayers(renderer.Context(), options.font, options.assets, error)) return false;
    if (!glass_) glass_ = std::make_unique<Components::ControlLayers>();
    const Size size{frame.width, frame.height};
    std::vector<Components::ControlOverlay> under;
    // Without the desktop's picture the glass has nothing to show: it stands on the window's colour.
    if (blind) under.push_back({{0.0, 0.0, size.width, size.height}, Components::AlertCornerRadius, Window::WindowBackground(options.appearance), 1.0, {}}), under.back().continuous = true;
    const std::vector<Components::ControlGlass> glasses{{Components::WindowGlass(size, Components::AlertCornerRadius, options.appearance, scale), std::nullopt}};
    glass_->Update(renderer.Layers(), under, glasses, size, scale);
    view->UpdateLayers(renderer.Layers(), size, scale, now);
    Components::SetLayerFrame(panel_, frame);
    Render::Layer* const order[] = {&glass_->Root(), &view->Root()};
    Components::ArrangeSublayers(panel_, order);
    Render::Layer* const all[] = {&panel_};
    Components::ArrangeSublayers(parent, all);
    return true;
}

//@own: what was made on the renderer's context, given back
void AlertPanel::Release() {
    Components::ArrangeSublayers(panel_, {});
    view->ReleaseLayers();
    if (glass_) glass_->Release();
    glass_.reset();
}

//@own: see the header
bool AlertPanel::Takes(Point at) const { return view->Input().Takes({at.x - frame.x, at.y - frame.y}); }

//@own: the control's under the pointer
void AlertPanel::Pointer(const Platform::PointerEvent& event) {
    view->OnPointer(Platform::PhaseOf(event.type), {event.position.x - frame.x, event.position.y - frame.y}, event.clicks, event.modifiers);
}

//@own: the button a key presses, else the view's
bool AlertPanel::Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
    if (const std::optional<std::size_t> button = Components::AlertButtonFor(content, key, modifiers)) {
        // The content may be another once the action has run.
        if (const std::function<void()> action = content.buttons[*button].action; phase == Runtime::KeyPhase::Down && action) action();
        return true;
    }
    return view->OnKey(key, phase, modifiers);
}

} // namespace Glassier::App
