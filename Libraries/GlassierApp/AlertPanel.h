#pragma once

// What AlertWindow shows, whatever window it is in: the alert's content on a window's glass, laid out, drawn and told of the events.
#include <GlassierApp/AlertWindow.h>

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Window/WindowRenderer.h>
#include <Glassier/Render/Layer.h>

#include <memory>
#include <optional>
#include <string>

namespace Glassier::App {

struct AlertPanel {
    // What shows past the panel: the glass's window is 75 larger on every side (AppKit sub_18B2168CC).
    static constexpr double kRoom = 75.0;
    using Shown = Runtime::State<Components::AlertContent>;

    AlertWindow::Options options;
    Components::AlertContent content;   // the last one shown
    std::unique_ptr<Components::HostingView> view;
    Rect frame{};                       // the panel's, in its window's points: the window's to place
    double now = 0.0;
    bool active = true;

    AlertPanel(AlertWindow::Options with, Components::AlertContent first);
    void Show(Components::AlertContent next);
    // The content laid out in a room, and the size it has there; nothing with *error.
    std::optional<Size> Lay(Size room, double scale, std::string* error);
    // The frame for a size the content has in a room: in its middle at first, a quarter of the free height above it; afterwards its top edge and
    // its middle stay.
    void Place(Size size, Size room, double scale);
    // At `frame`, as it was laid out last. `blind`: with no picture of what is behind for its glass.
    bool Draw(Platform::WindowRenderer& renderer, Render::Layer& parent, double scale, bool blind, std::string* error);
    void Release();
    // Whether a control of it is at a point, which the panel's background is not.
    bool Takes(Point at) const;
    void Pointer(const Platform::PointerEvent& event);
    bool Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers);

private:
    std::shared_ptr<std::unique_ptr<Shown>> written_ = std::make_shared<std::unique_ptr<Shown>>();
    std::unique_ptr<Components::ControlLayers> glass_;
    std::shared_ptr<const Components::LabelMeasure> measure_;
    Render::Layer panel_;
};

} // namespace Glassier::App
