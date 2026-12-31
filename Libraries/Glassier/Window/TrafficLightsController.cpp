#include <Glassier/Window/TrafficLightsController.h>

#include <Glassier/Window/Metrics.h>

#include <algorithm>
#include <array>

namespace Glassier::Window {

namespace {

//@re D DesignLibrary sub_195E3AD5C
constexpr Runtime::SpringParameters GlyphSpring{0.1, 1.0};

//@re D SwiftUICore FluidSpringAnimation.function.getter
constexpr Runtime::SpringParameters PressFadeSpring{0.5, 1.0};

//@re D AppKit off_1E07077A8
constexpr int StateDisabled = 1, StateHover = 2, StatePressed = 3;

//@own: index of the traffic-light frame that holds the point, -1 for none; frames are half open
int FrameAt(Point p, const TitlebarToolbar& toolbar) {
    const std::array<Rect, 3> frames = TrafficLightFrames(toolbar);
    for (int i = 0; i < 3; ++i) {
        const Rect& f = frames[static_cast<std::size_t>(i)];
        if (p.x >= f.x && p.x < f.x + f.width && p.y >= f.y && p.y < f.y + f.height) return i;
    }
    return -1;
}

//@re D AppKit -[NSWindow _groupFrameForStandardWindowButtonTypes:inView:includeObscured:]
bool InGroup(Point p, const TitlebarToolbar& toolbar) {
    const std::array<Rect, 3> frames = TrafficLightFrames(toolbar);
    const Rect& first = frames.front();
    const Rect& last = frames.back();
    const double minX = first.x, minY = std::min({frames[0].y, frames[1].y, frames[2].y});
    const double maxX = last.x + last.width;
    const double maxY = std::max({frames[0].y + frames[0].height, frames[1].y + frames[1].height, frames[2].y + frames[2].height});
    return p.x >= minX && p.x < maxX && p.y >= minY && p.y < maxY;
}

//@re D AppKit -[NSWindow _setNeedsZoom:]
Action ActionOf(int index, bool optionDown, bool fullScreen) {
    // Close sends _close:, minimize sends miniaturize: (Option: every window), the zoom button sends
    // _setNeedsZoom:, which toggles full screen, or zooms with Option while not in full screen.
    switch (index) {
    case 0: return Action::Close;
    case 1: return optionDown ? Action::MinimizeAll : Action::Minimize;
    case 2: return optionDown && !fullScreen ? Action::Zoom : Action::ToggleFullScreen;
    default: return Action::None;
    }
}

struct PressState {
    int armed;    // the held button, -1 none
    bool inside;  // the pointer is inside its frame
};

struct PressOutcome {
    PressState state;
    bool fire;
    bool consumed;
};

//@re D AppKit -[NSControl _mouseDown:]
PressOutcome ApplyPressRule(PressState state, const Platform::PointerEvent& event, int hit, bool hitEnabled) {
    // A press on an enabled button starts tracking (a disabled one is not consumed). While held, the
    // button is highlighted exactly while the pointer is inside its frame; leaving and re-entering
    // neither cancels nor re-arms. A left release fires when the last move left the pointer inside the
    // held frame, wherever the release itself lands (NSControlTrackMouse ends tracking on the release
    // before any inside test; once the pointer has left, a release does not fire). Cancel ends
    // tracking. The window's Leave is the pointer being outside.
    using Type = Platform::PointerEvent::Type;
    switch (event.type) {
    case Type::Cancel:
        return {{-1, false}, false, false};
    case Type::Leave:
        return {{state.armed, false}, false, false};
    case Type::Down:
        if (event.button != 0) return {state, false, false};
        if (hit >= 0 && hitEnabled) return {{hit, true}, false, true};
        return {{-1, false}, false, false};
    case Type::Move:
        if (state.armed >= 0) return {{state.armed, hit == state.armed}, false, false};
        return {state, false, false};
    case Type::Up:
        if (event.button != 0) return {state, false, false};
        return {{-1, false}, state.armed >= 0 && state.inside, state.armed >= 0};
    }
    return {state, false, false};
}
//@re D AppKit -[_NSThemeWidgetCell _bezelInteractionState]
int InteractionStateOf(bool enabled, bool held, bool hover) {
    if (!enabled) return StateDisabled;
    if (held) return StatePressed;
    return hover ? StateHover : 0;
}

} // namespace
//@own: all three buttons idle, enabled, glyphs hidden and settled
TrafficLightsController::TrafficLightsController()
    : glyph_{{Runtime::Spring(GlyphSpring, 0.0), Runtime::Spring(GlyphSpring, 0.0), Runtime::Spring(GlyphSpring, 0.0)}},
      press_{{Runtime::Spring(PressFadeSpring, 0.0), Runtime::Spring(PressFadeSpring, 0.0), Runtime::Spring(PressFadeSpring, 0.0)}} {}

//@own: one pointer event: hover from the position, press and fire by the tracking rule
Fired TrafficLightsController::OnPointer(const Platform::PointerEvent& event) {
    using Type = Platform::PointerEvent::Type;
    if (event.type == Type::Leave) {
        hover_ = false;
    } else if (event.type != Type::Cancel) {
        hover_ = !liveResize_ && InGroup(event.position, toolbar_);
    }
    const bool positional = event.type != Type::Cancel && event.type != Type::Leave;
    const int hit = positional ? FrameAt(event.position, toolbar_) : -1;
    const bool hitEnabled = hit >= 0 && enabled_[static_cast<std::size_t>(hit)];
    const PressOutcome outcome = ApplyPressRule({armed_, insideArmed_}, event, hit, hitEnabled);
    const int previousArmed = armed_;
    armed_ = outcome.state.armed;
    UpdateFlex(previousArmed, event);
    insideArmed_ = outcome.state.inside;
    Fired fired;
    fired.consumed = outcome.consumed;
    if (outcome.fire) fired.action = ActionOf(previousArmed, optionDown_, fullScreen_);
    Refresh();
    return fired;
}

//@re D AppKit -[NSDragEventTracker trackEvent:usingHandler:]
void TrafficLightsController::UpdateFlex(int previousArmed, const Platform::PointerEvent& event) {
    // The flex follows the hold: the window sends the mouse down to the gesture recognizers before the button's mouseDown:, so
    // the long press begins with the press; the button's tracking loop then takes the drags and the release off the queue and
    // sends only scroll wheel events on, so the press never sees the pointer move (no stretch) and ends when tracking returns,
    // on the release, wherever the pointer went.
    const std::array<Rect, 3> frames = TrafficLightFrames(toolbar_);
    if (previousArmed != armed_) {
        if (previousArmed >= 0) flex_[static_cast<std::size_t>(previousArmed)].End();
        if (armed_ >= 0) flex_[static_cast<std::size_t>(armed_)].Begin(event.position, frames[static_cast<std::size_t>(armed_)]);
    }
}

//@own: the window's active flag, kept for the painter
void TrafficLightsController::OnWindowActive(bool active) {
    windowActive_ = active;
}

//@own: the Option key's state, kept for the fired action and the zoom variant
void TrafficLightsController::OnModifiers(bool optionDown) {
    optionDown_ = optionDown;
}

//@re D AppKit -[_NSThemeWidgetCell widgetType]
ZoomVariant TrafficLightsController::Zoom() const {
    // Not in full screen, Option turns the full-screen button into the plain zoom (widget type 2); the flags monitor runs only during group hover.
    // In full screen the widget is type 5, fullscreen(.exit), whatever Option, the tile filling the screen (FullScreen.md).
    if (fullScreen_) return ZoomVariant::FullScreenExit;
    return (hover_ && optionDown_) ? ZoomVariant::Expand : ZoomVariant::FullScreenEnter;
}

//@re D AppKit -[NSWindow _updateButtonsForModeChanged]
void TrafficLightsController::OnFullScreen(bool fullScreen) {
    // Entering or leaving full screen updates the buttons: minimize is disabled in full screen (unless the app config
    // NSWindowAllowMiniturizeInFullScreen, off by default), close stays enabled, and the third button changes its widget type.
    fullScreen_ = fullScreen;
    SetEnabled(1, !fullScreen);
    Refresh();
}

//@own: a live resize in progress hides the group hover, as -[NSThemeFrame _mouseInGroup:] answers false during it
void TrafficLightsController::OnLiveResize(bool live) {
    liveResize_ = live;
    if (live) hover_ = false;
    Refresh();
}

//@own: enables or disables a button; a held button that is disabled is released without firing
void TrafficLightsController::SetEnabled(int index, bool enabled) {
    if (index < 0 || index > 2) return;
    enabled_[static_cast<std::size_t>(index)] = enabled;
    flex_[static_cast<std::size_t>(index)].SetEnabled(enabled);
    if (!enabled && armed_ == index) {
        armed_ = -1;
        insideArmed_ = false;
    }
    Refresh();
}

//@own: the document-edited flag of the close button; unanimated, the glyph springs land on their targets at once (the state a window is created in, with no fade-in)
void TrafficLightsController::SetEdited(bool edited, bool animated) {
    edited_ = edited;
    Refresh();
    if (!animated) {
        for (Runtime::Spring& spring : glyph_) spring.Jump(spring.Target());
    }
}

//@own: the reduce motion setting for the three flex states
void TrafficLightsController::SetReduceMotion(bool reduceMotion) {
    for (FlexState& flex : flex_) flex.SetReduceMotion(reduceMotion);
}

//@own: moves the springs on
void TrafficLightsController::Advance(double seconds) {
    for (FlexState& flex : flex_) flex.Advance(seconds);
    for (Runtime::Spring& spring : glyph_) spring.Advance(seconds);
    for (Runtime::Spring& spring : press_) spring.Advance(seconds);
}

//@own: the visual of button `index`, idle values for an index out of range
TrafficLightVisual TrafficLightsController::Visual(int index) const {
    if (index < 0 || index > 2) return {};
    const std::size_t i = static_cast<std::size_t>(index);
    return {state_[i], glyph_[i].Value(), press_[i].Value(), flex_[i].Transform()};
}

//@own: the three visuals in close, minimize, zoom order
std::array<TrafficLightVisual, 3> TrafficLightsController::Visuals() const {
    return {Visual(0), Visual(1), Visual(2)};
}

//@own: whether any glyph, press or flex spring is still moving
bool TrafficLightsController::NeedsFrame() const {
    for (std::size_t i = 0; i < 3; ++i) {
        if (!glyph_[i].Settled() || !press_[i].Settled() || flex_[i].NeedsFrame()) return true;
    }
    return false;
}


//@own: recomputes every button's interaction state and the targets of its springs
void TrafficLightsController::Refresh() {
    for (std::size_t i = 0; i < 3; ++i) {
        const int index = static_cast<int>(i);
        const int state = InteractionStateOf(enabled_[i], armed_ == index && insideArmed_, hover_);

        state_[i] = state;
        // The hidden rule sets the opacity's target, 0 when hidden else the reveal amount 1.0; the opacity is what animates (WindowControl.md, State tuple and Behavior).
        glyph_[i].SetTarget(TrafficLightGlyphHidden(index, edited_, state) ? 0.0 : 1.0);
        // The press capsule turns on without animation and fades out with Animation.default (WindowControl.md, Press).
        if (state == StatePressed) {
            press_[i].Jump(1.0);
        } else {
            press_[i].SetTarget(0.0);
        }
    }
}

} // namespace Glassier::Window
