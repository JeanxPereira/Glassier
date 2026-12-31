#include <Glassier/Window/WindowState.h>

namespace Glassier::Window {

//@own: a notification goes to the observer, if there is one
void WindowStateMachine::Notify(Notification notification) {
    if (callbacks_.notify) callbacks_.notify(notification);
}

//@own: an effect goes to the host, if there is one
void WindowStateMachine::Do(EffectKind kind, bool animate) {
    if (callbacks_.effect) callbacks_.effect(Effect{kind, animate});
}

//@re D AppKit -[NSWindow _windowTransformAnimationDidEnd:]
void WindowStateMachine::EndRunning() {
    if (running_ == Running::None) return;
    const Running ended = running_;
    running_ = Running::None;
    Notify(ended == Running::OrderIn ? Notification::DidOrderOnScreenAndFinishAnimating : Notification::DidOrderOffScreenAndFinishAnimating);
}

//@re D AppKit -[NSWindow _reallyDoOrderWindowOutRelativeTo:]
void WindowStateMachine::OrderOutNow(bool animate) {
    // _doOrderWindow: starts the animation and then orders the window out at once, so the flags do not wait for it.
    if (animate) {
        EndRunning();
        running_ = Running::OrderOut;
        Do(EffectKind::OrderOutAnimated);
    } else if (running_ != Running::None) {
        // A plain order-out stops a running transform.
        EndRunning();
        Do(EffectKind::StopTransform);
    }
    Notify(Notification::WillOrderOffScreen);
    visible_ = false;
    if (!animate) Do(EffectKind::OrderOut);
    Notify(Notification::DidOrderOffScreen);
}

//@re D AppKit -[NSWindow _finishClosingWindow]
void WindowStateMachine::Destroy() {
    Do(EffectKind::Destroy);
}

//@re D AppKit -[NSWindow _doOrderWindow:]
void WindowStateMachine::OrderFront(bool animate) {
    // A visible window is not ordered in again; a miniaturized one returns through the Dock's restore.
    if (closed_ || miniaturized_ || visible_) return;
    visible_ = true;
    if (animate) {
        EndRunning();
        running_ = Running::OrderIn;
        Do(EffectKind::OrderInAnimated);
        return;
    }
    if (running_ != Running::None) {
        EndRunning();
        Do(EffectKind::StopTransform);
    }
    Do(EffectKind::OrderIn);
}

//@re D AppKit -[NSWindow _doOrderWindow:]
void WindowStateMachine::OrderOut(bool animate) {
    // A window that is not visible has nothing to order out and nothing to animate.
    if (!visible_) return;
    OrderOutNow(animate);
}

//@re D AppKit -[NSWindow _close:]
bool WindowStateMachine::PerformClose(bool animate) {
    if (closed_) return false;
    if (callbacks_.shouldClose && !callbacks_.shouldClose()) return false;
    Close(animate);
    return true;
}

//@re D AppKit -[NSWindow _finishClosingWindow]
void WindowStateMachine::Close(bool animate) {
    if (closed_) return;
    Notify(Notification::WillClose);
    closed_ = true;
    if (miniaturized_) {
        // CoreDockRemoveItem and _setIsMinimized:NO.
        miniaturized_ = false;
        minimizePending_ = false;
        restorePending_ = false;
    }
    if (visible_) OrderOutNow(animate);
    Notify(Notification::DidClose);
    // The window goes when the order-out animation ends; with none running it goes now.
    if (running_ == Running::None) Destroy();
}

//@re D AppKit -[NSWindow _windowTransformAnimationDidEnd:]
void WindowStateMachine::TransformFinished() {
    if (running_ == Running::None) return;
    const Running ended = running_;
    running_ = Running::None;
    // The cleanup block orders the window out through the window manager before the end is announced.
    if (ended == Running::OrderOut && !visible_) Do(EffectKind::OrderOut);
    Notify(ended == Running::OrderIn ? Notification::DidOrderOnScreenAndFinishAnimating : Notification::DidOrderOffScreenAndFinishAnimating);
    if (ended == Running::OrderOut && closed_) Destroy();
}

//@own: the system's minimize replaces the window on the screen, so a transform in flight would play on a window that is leaving; AppKit does not say
void WindowStateMachine::StopForMinimize() {
    if (running_ == Running::None) return;
    EndRunning();
    Do(EffectKind::StopTransform);
}

//@re D AppKit -[NSWindow _prepareToMinimizeCore]
bool WindowStateMachine::Miniaturize() {
    if (closed_ || miniaturized_) return false;
    Notify(Notification::WillMiniaturize);
    Notify(Notification::WillOrderOffScreen);
    miniaturized_ = true;
    wasVisibleBeforeMinimization_ = visible_;
    StopForMinimize();
    visible_ = false;
    minimizePending_ = true;
    Do(EffectKind::Minimize, wasVisibleBeforeMinimization_);
    return true;
}

//@re D AppKit -[NSWindow _finishMinimizeToDock]
void WindowStateMachine::MinimizeFinished() {
    if (!minimizePending_) return;
    minimizePending_ = false;
    Notify(Notification::DidMiniaturize);
    if (wasVisibleBeforeMinimization_) Notify(Notification::DidOrderOffScreen);
}

//@re D AppKit -[NSWindow _minimizeSucceeded:]
void WindowStateMachine::MinimizeFailed() {
    if (!minimizePending_) return;
    minimizePending_ = false;
    miniaturized_ = false;
    visible_ = true;
}

//@re D AppKit -[NSWindow _prepareToUnMinimizeFromDock:forceActivation:wantsToBeKey:]
bool WindowStateMachine::Deminiaturize(bool wantsKey) {
    if (closed_ || !miniaturized_) return false;
    Notify(Notification::WillOrderOnScreen);
    miniaturized_ = false;
    if (wantsKey) visible_ = true;
    restorePending_ = true;
    Do(EffectKind::Restore);
    return true;
}

//@re D AppKit -[NSWindow _finishDeminiaturizeFromDock:]
void WindowStateMachine::RestoreFinished() {
    if (!restorePending_) return;
    restorePending_ = false;
    visible_ = true;
    Notify(Notification::DidDeminiaturize);
    Notify(Notification::DidOrderOnScreen);
}

} // namespace Glassier::Window
