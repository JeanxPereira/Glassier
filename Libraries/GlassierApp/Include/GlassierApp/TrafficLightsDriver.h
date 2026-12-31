#pragma once

// Drives the traffic-light controller from the host's events and its frame clock.
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Window/TrafficLightsController.h>

#include <array>
#include <chrono>
#include <functional>
#include <optional>
#include <utility>

namespace Glassier::App {

class TrafficLightsDriver {
public:
    //@own: onFired receives every action that fires; requestFrame asks the host for a frame (it may be empty in tests); wallSeconds is a monotonic clock in any epoch, used to place an event between two frames (the steady clock when empty)
    TrafficLightsDriver(std::function<void(const Window::Fired&)> onFired, std::function<void()> requestFrame,
                        std::function<double()> wallSeconds = {})
        : onFired_(std::move(onFired)), requestFrame_(std::move(requestFrame)), wall_(std::move(wallSeconds)) {
        if (!wall_) {
            wall_ = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
        }
    }

    // An event changes the targets at its own time, not at the frame that follows it: the springs are
    // brought to the time of the event first, and the event's time is placed on the frames' clock from
    // the last frame's time and the wall clock since.
    //@own: one pointer event; a frame is asked for when the look changed or a spring is moving
    void OnPointer(const Platform::PointerEvent& event) {
        AdvanceToNow();
        const std::array<Window::TrafficLightVisual, 3> before = controller_.Visuals();
        const Window::Fired fired = controller_.OnPointer(event);
        if (fired.action != Window::Action::None && onFired_) onFired_(fired);
        if (controller_.Visuals() != before || controller_.NeedsFrame()) Request();
    }

    //@own: the accessibility reduce motion setting; off by default
    void SetReduceMotion(bool reduceMotion) {
        AdvanceToNow();
        controller_.SetReduceMotion(reduceMotion);
        Request();
    }

    //@own: the window's active flag
    void OnActivation(bool active) { controller_.OnWindowActive(active); }

    //@own: the window's toolbar, where the buttons sit
    void SetToolbar(const Window::TitlebarToolbar& toolbar) { controller_.SetToolbar(toolbar); }
    // Button `index` (0 close, 1 minimize, 2 zoom) live or not: a style mask without its bit leaves the button shown and not live.
    void SetEnabled(int index, bool enabled) { controller_.SetEnabled(index, enabled); }

    //@own: the Option key's state
    void OnOption(bool optionDown) {
        AdvanceToNow();
        const Window::ZoomVariant before = controller_.Zoom();
        controller_.OnModifiers(optionDown);
        if (controller_.Zoom() != before) Request();
    }

    //@own: full screen entered or left
    void OnFullScreen(bool fullScreen) {
        AdvanceToNow();
        controller_.OnFullScreen(fullScreen);
        Request();
    }

    // A frame asked for as the size loop starts takes the window's thread as the first size arrives, and that size's frame then
    // goes a compositor frame late (measured, GlassierDemo --liquid-glass --window-capture resize-modal: 26 ms in place of 13.3);
    // the loop starts with the pointer on an edge, where it changes nothing the buttons show.
    //@own: a live resize began or ended; a frame is asked for only when the look changed or a spring is moving
    void OnLiveResize(bool live) {
        AdvanceToNow();
        const std::array<Window::TrafficLightVisual, 3> before = controller_.Visuals();
        controller_.OnLiveResize(live);
        if (controller_.Visuals() != before || controller_.NeedsFrame()) Request();
    }

    // The controller moves on by the time since the previous frame. A frame that follows an idle
    // stretch starts the clock (a step of 0), so an animation begins at its first drawn frame, not
    // at the time the last one ended. While a spring is moving the next frame is asked for.
    //@own: the frame clock of the controller; called with the frame's time from the host's paint callback
    void Frame(double timeSeconds) {
        controller_.Advance(last_ ? timeSeconds - *last_ : 0.0);
        anchorFrame_ = timeSeconds;
        anchorWall_ = wall_();
        haveAnchor_ = true;
        if (controller_.NeedsFrame()) {
            last_ = timeSeconds;
            Request();
        } else {
            last_.reset();
        }
    }

    //@own: the document-edited flag of the close button; a frame is asked for
    void SetEdited(bool edited, bool animated = true) {
        AdvanceToNow();
        controller_.SetEdited(edited, animated);
        Request();
    }


    //@own: the controller, for the painter
    const Window::TrafficLightsController& Controller() const { return controller_; }

private:
    // Moves the controller to the time of an event that arrives now; before the first frame there is no clock to place it on.
    void AdvanceToNow() {
        if (!haveAnchor_) return;
        const double now = anchorFrame_ + (wall_() - anchorWall_);
        if (last_ && now > *last_) controller_.Advance(now - *last_);
        if (!last_ || now > *last_) last_ = now;
    }

    void Request() {
        if (requestFrame_) requestFrame_();
    }

    Window::TrafficLightsController controller_;
    std::function<void(const Window::Fired&)> onFired_;
    std::function<void()> requestFrame_;
    std::function<double()> wall_;
    std::optional<double> last_;
    double anchorFrame_ = 0.0, anchorWall_ = 0.0;
    bool haveAnchor_ = false;
};

// What the painter takes for one frame: the window's state and the three buttons' visuals.
struct TrafficLightPaintInput {
    Window::TrafficLightWindowState window;
    std::array<Window::TrafficLightVisual, 3> buttons;
};

// The one place where the controller's per-button state meets the painter. The appearance is the
// frame's own and the frame source sets it, as it does the active state from the request.
//@own: the paint-side mapping of the driver's controller to what the traffic lights are painted from
inline TrafficLightPaintInput MapToPaint(const TrafficLightsDriver& driver) {
    TrafficLightPaintInput input;
    input.window.active = driver.Controller().WindowActive() ? ActiveState::Active : ActiveState::Inactive;
    input.window.edited = driver.Controller().Edited();
    input.window.zoom = driver.Controller().Zoom();
    input.window.toolbar = driver.Controller().Toolbar();
    input.buttons = driver.Controller().Visuals();
    return input;
}

} // namespace Glassier::App
