#pragma once

#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/ToolTip.h>
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Window/WindowRenderer.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The tool tips of a window's views (Element::Help): each a popup of the window where the platform has popups, and in the window's tree elsewhere.
// All calls from the thread of the window.
namespace Glassier::App {

class ToolTips {
public:
    ToolTips();
    ~ToolTips();
    void SetHost(Platform::WindowHost* host);
    // What the pointer is over, `popover` for a view of a popover's own window. True when a frame is wanted.
    bool Over(const std::optional<Runtime::InputRouter::HelpAt>& help, Point pointer, double now, bool popover = false);
    // The tip gone at once: a press, a key, a menu, a window that is not active.
    void Abort(double now);
    // At each frame of the window. False and *error when the tip cannot be drawn.
    bool Update(Platform::WindowRenderer& renderer, Size body, double scale, double now, Appearance appearance, const std::shared_ptr<const Components::LabelMeasure>& measure,
                const std::filesystem::path& font, const std::filesystem::path& resources, std::string* error);
    // The tip in the window's tree, over everything; none when it is a popup.
    std::vector<Render::Layer*> Layers();
    // In how many seconds a frame is wanted.
    std::optional<double> Wake(double now) const;
    // What was made on the renderers' contexts, given back.
    void Release();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::App
