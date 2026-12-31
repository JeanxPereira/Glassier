#pragma once

#include <Glassier/Window/WindowHost.h>
#include <Glassier/Window/Metrics.h>

#include <optional>

// When the zoom button's menu opens (Notes: AppKit\ZoomButtonMenu26B131.md, section 6): the pointer resting on the button, or the button
// held. It knows the button's place and the time, no menu.
namespace Glassier::Window {

inline constexpr double ZoomMenuHoverSeconds = 0.7;     // NSZoomButtonMenuHoverTimeout
inline constexpr double ZoomMenuHandoffSeconds = 0.5;   // NSZoomButtonDragHandoffTimeout
inline constexpr double ZoomMenuExitMargin = 8.0;       // how far past the button the pointer is still on it

class ZoomMenuTrigger {
public:
    enum class Opened { Hover, Held };

    void SetToolbar(const TitlebarToolbar& toolbar) { toolbar_ = toolbar; }
    // `live`: the button is enabled and its window the active one.
    void OnPointer(const Platform::PointerEvent& event, bool live, double now);
    // The window moved, was sized, went in or out of full screen or closed: the pointer must come to the button anew.
    void Cancel();

    // When the menu is due, if it is to open; what opened it, once that time has come.
    std::optional<double> Deadline() const { return hover_ ? hover_ : held_; }
    std::optional<Opened> Due(double now);

private:
    TitlebarToolbar toolbar_;
    bool inside_ = false;
    std::optional<double> hover_, held_;
};

} // namespace Glassier::Window
