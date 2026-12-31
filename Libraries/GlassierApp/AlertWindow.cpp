#include "AlertPanel.h"

#include <memory>
#include <utility>

namespace Glassier::App {

//@own: the panel in a body, its keys and its pointer
WindowContent AlertWindow::WithoutWindow(Options options, Components::AlertContent content) {
    const auto panel = std::make_shared<AlertPanel>(std::move(options), std::move(content));
    WindowContent out;
    out.layers = [panel](Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance appearance, std::string* error) {
        panel->options.appearance = appearance, panel->now += 1.0 / 60.0;
        const std::optional<Size> size = panel->Lay(body, scale, error);
        if (!size) return false;
        panel->Place(*size, body, scale);
        return panel->Draw(renderer, parent, scale, false, error);
    };
    out.active = [panel](bool active) { panel->active = active; };
    out.moving = [panel] { return panel->view->NeedsFrame(); };
    out.pointer = [panel](const Platform::PointerEvent& event) { return Platform::OtherButton(event) || (panel->Pointer(event), true); };
    out.key = [panel](Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) { return panel->Key(key, phase, modifiers); };
    out.released = [panel] { panel->Release(); };
    return out;
}

} // namespace Glassier::App
