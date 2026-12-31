#pragma once

#include <Glassier/Window/WindowHost.h>
#include <Glassier/Runtime/Spring.h>
#include <Glassier/Types.h>
#include <Glassier/Window/Flex.h>
#include <Glassier/Window/TrafficLights.h>

#include <array>

// The behavior and the time of the three traffic lights: which button is pressed, whether the pointer
// is inside the group, and the springs that fade the glyph and the press capsule. It draws nothing;
// the painter reads Visuals() once per frame (TrafficLightVisual: interactionState 0 idle, 1 disabled, 2 group hover, 3 pressed; the opacities as animated here). Notes: AppKit\TrafficLights.md (Group hover, Cell
// state, Behavior), DesignLibrary\WindowControl.md (State tuple, Behavior).
//
// Time is explicit: the caller calls Advance(seconds) with the time since the previous frame before
// it reads the visuals, and keeps asking for frames while NeedsFrame() is true.
//
// The hosting spring (response 0.2, dampingFraction 0.9) animates only a change to the extra-large
// control size and does not apply here. The reveal amount is 1.0: the view passes 0.0 only when the
// button is obscured, which the template never is (Notes\AppKit\TrafficLights.md, "Hosting
// animation, reveal and clipping"). The zoom button's menu opens by its own rule (ZoomMenuTrigger.h).
// Out of scope: full-screen state.
namespace Glassier::Window {

// What a click on a button asks of the window (AppKit\TrafficLights.md, "Zoom variant and click",
// "Minimize and close actions"): close; minimize, or MinimizeAll with Option; the zoom button toggles
// full screen, or zooms with Option while not in full screen.
enum class Action { None, Close, Minimize, MinimizeAll, ToggleFullScreen, Zoom };

// The result of one pointer event. `action` is what fired, on a left release while the pointer was inside the held button.
// `consumed` is whether the event went to an enabled button (a press that armed it, or the release
// that ends it); a click on a disabled button, or outside the buttons, is not consumed and goes on to
// the window.
struct Fired {
    Action action = Action::None;
    bool consumed = false;
};

class TrafficLightsController {
public:
    TrafficLightsController();

    // Pointer routing and hover. Only the left button (code 0) arms or fires. A held button shows
    // pressed while the pointer is inside its frame and keeps its hold when the pointer leaves and
    // comes back; the action fires on the release while inside (by the last move), never after leaving. Group hover
    // follows the position alone.
    Fired OnPointer(const Platform::PointerEvent& event);

    // Whether the window is the active one. It does not change the interaction state (SwiftUI reads
    // appearsActive itself); the painter reads WindowActive().
    void OnWindowActive(bool active);

    // Where the buttons sit: the window's toolbar (Metrics.h); the template without one.
    void SetToolbar(const TitlebarToolbar& toolbar) { toolbar_ = toolbar; }
    const TitlebarToolbar& Toolbar() const { return toolbar_; }

    // The Option key, the stand-in of the modifier flag the zoom button reads.
    void OnModifiers(bool optionDown);

    // What the third button shows: full-screen enter, or expand while Option is down during group
    // hover (the flags monitor runs only while the pointer is over the group).
    ZoomVariant Zoom() const;

    // A live resize of the window began or ended; no group hover during it (`-_mouseInGroup:`).
    void OnLiveResize(bool live);

    // index 0 close, 1 minimize, 2 zoom. A disabled button never arms; disabling a held button
    // releases it without firing.
    void SetEnabled(int index, bool enabled);

    // The window entered (true) or left full screen: minimize disabled and enabled again, the third button exits full screen.
    void OnFullScreen(bool fullScreen);

    // The document is edited: the close button shows its glyph at every interaction state. With
    // `animated` false the glyph is at its target at once (the state a window starts in).
    void SetEdited(bool edited, bool animated = true);

    // The accessibility reduce motion setting, off by default: the flex stays the identity.
    void SetReduceMotion(bool reduceMotion);

    // Moves every spring on by `seconds`.
    void Advance(double seconds);

    TrafficLightVisual Visual(int index) const;
    std::array<TrafficLightVisual, 3> Visuals() const;

    // True while any spring is unsettled, the four flex springs of each button included.
    bool NeedsFrame() const;

    bool Edited() const { return edited_; }
    bool WindowActive() const { return windowActive_; }
    bool OptionDown() const { return optionDown_; }

private:
    void Refresh();
    void UpdateFlex(int previousArmed, const Platform::PointerEvent& event);

    std::array<bool, 3> enabled_{true, true, true};
    std::array<int, 3> state_{};
    std::array<Runtime::Spring, 3> glyph_;
    std::array<Runtime::Spring, 3> press_;
    std::array<FlexState, 3> flex_;
    int armed_ = -1;           // index of the held button, -1 none
    bool insideArmed_ = false; // the pointer is inside the held button's frame
    bool hover_ = false;
    bool liveResize_ = false;
    bool edited_ = false;
    bool windowActive_ = true;
    bool optionDown_ = false;
    bool fullScreen_ = false;
    TitlebarToolbar toolbar_;
};

} // namespace Glassier::Window
