#include <Glassier/Window/ZoomMenuTrigger.h>

namespace Glassier::Window {

namespace {

//@own: whether a point is in a rectangle grown by `by` on every side
bool Within(const Rect& r, Point p, double by) { return p.x >= r.x - by && p.y >= r.y - by && p.x < r.x + r.width + by && p.y < r.y + r.height + by; }

} // namespace

// The hover begins as the pointer enters the button and only then: a press ends it for as long as the pointer stays (mouseEntered:,
// _setMouseTrackingInRect:ofView:, _handleInteractionInRect:, startTrackingAt:inView:).
//@re D AppKit -[_NSThemeZoomWidgetCell startTrackingHover]
void ZoomMenuTrigger::OnPointer(const Platform::PointerEvent& event, bool live, double now) {
    using Type = Platform::PointerEvent::Type;
    if (event.type == Type::Leave || event.type == Type::Cancel) {
        inside_ = false;
        hover_.reset();
        if (event.type == Type::Cancel) held_.reset();
        return;
    }
    const Rect button = TrafficLightFrames(toolbar_)[2];
    const bool on = Within(button, event.position, 0.0);
    if (event.type == Type::Down) {
        hover_.reset(), held_.reset();
        if (event.button == 0 && on && live) held_ = now + ZoomMenuHandoffSeconds;
    } else if (event.type == Type::Up && event.button == 0) {
        held_.reset();
    }
    if (inside_ && !Within(button, event.position, ZoomMenuExitMargin)) inside_ = false, hover_.reset();
    // A button that is not live yet (its window comes forward, a player's lights come back) is entered once it is.
    if (!inside_ && on && live) {
        inside_ = true;
        if (event.type == Type::Move && !held_) hover_ = now + ZoomMenuHoverSeconds;
    }
}

//@re D AppKit -[_NSThemeZoomWidgetCell addHoverObservers]
void ZoomMenuTrigger::Cancel() { hover_.reset(), held_.reset(); }

//@re D AppKit -[_NSThemeZoomWidgetCell showMenu:withCallout:]
std::optional<ZoomMenuTrigger::Opened> ZoomMenuTrigger::Due(double now) {
    if (hover_ && now >= *hover_) return hover_.reset(), Opened::Hover;
    if (held_ && now >= *held_) return held_.reset(), Opened::Held;
    return std::nullopt;
}

} // namespace Glassier::Window
