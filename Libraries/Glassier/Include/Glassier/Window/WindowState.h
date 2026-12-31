#pragma once

#include <functional>
#include <utility>

// The state of a titled window and the order of its flag writes, notifications and effects, for ordering in and out,
// closing, miniaturizing and deminiaturizing. Notes: AppKit\WindowStates.md, AppKit\WindowAnimations.md.
//
// The flags flip at the start of a transition; the notification that names its end (`DidMiniaturize`,
// `DidDeminiaturize`, `...AndFinishAnimating`) comes when the effect that carries it out ends, and the caller
// says when that is. An effect is what the caller must do to the window in response: the machine starts none
// and waits for none. All calls from one thread; callbacks run inside the call that causes them.
namespace Glassier::Window {

enum class Notification {
    WillClose,
    DidClose,
    WillOrderOffScreen,
    DidOrderOffScreen,
    DidOrderOffScreenAndFinishAnimating,
    DidOrderOnScreenAndFinishAnimating,
    WillMiniaturize,
    DidMiniaturize,
    WillOrderOnScreen,
    DidDeminiaturize,
    DidOrderOnScreen,
    // Full screen (AppKit\FullScreen.md): will-enter before the frame changes, did-enter after; the same for the exit.
    WillEnterFullScreen,
    DidEnterFullScreen,
    WillExitFullScreen,
    DidExitFullScreen,
};

enum class EffectKind {
    OrderIn,           // show the window, no animation
    OrderInAnimated,   // show it with the order-in transform, replacing any running transform
    OrderOut,          // hide the window, no animation
    OrderOutAnimated,  // run the order-out transform, replacing any running transform; the window hides when it ends
    StopTransform,     // end the running transform at once and leave the window at rest
    Minimize,          // the Dock's effect: the system minimizes the window
    Restore,           // the Dock's effect: the system restores the window
    Destroy,           // the window goes away
};

struct Effect {
    EffectKind kind;
    // Minimize: false when the window was not visible before (the Dock's `animate` key).
    bool animate = true;
};

struct StateCallbacks {
    std::function<void(Notification)> notify;
    // windowShouldClose:, asked by the close button and performClose:, not by close. Empty answers yes.
    std::function<bool()> shouldClose;
    std::function<void(const Effect&)> effect;
};

class WindowStateMachine {
public:
    explicit WindowStateMachine(StateCallbacks callbacks) : callbacks_(std::move(callbacks)) {}

    // orderFront: `animate` is the caller's answer to the animation rules it owns (Reduce Motion, the application's state).
    // Does nothing for a window that is visible, closed or miniaturized.
    void OrderFront(bool animate);
    // orderOut:, the same rules.
    void OrderOut(bool animate);
    // performClose: and the close button. False when windowShouldClose: refused or the window is already closed.
    bool PerformClose(bool animate);
    // close: no windowShouldClose:.
    void Close(bool animate);
    // The running transform ended on its own (its duration passed).
    void TransformFinished();

    // miniaturize:, after the checks the caller owns (the minimize button's enabled rule). False when the window is
    // closed or already miniaturized.
    bool Miniaturize();
    // The system finished minimizing.
    void MinimizeFinished();
    // The system could not minimize: the window is back.
    void MinimizeFailed();
    // deminiaturize:. `wantsKey`: the window is to become key, which makes it visible at the start. False when the
    // window is not miniaturized.
    bool Deminiaturize(bool wantsKey);
    // The system finished restoring.
    void RestoreFinished();

    bool Visible() const { return visible_; }
    bool Miniaturized() const { return miniaturized_; }
    bool Closed() const { return closed_; }
    // A transform is running, and which.
    bool Transforming() const { return running_ != Running::None; }
    bool TransformIsOrderOut() const { return running_ == Running::OrderOut; }
    bool MinimizePending() const { return minimizePending_; }
    bool RestorePending() const { return restorePending_; }

private:
    enum class Running { None, OrderIn, OrderOut };

    void Notify(Notification);
    void Do(EffectKind, bool animate = true);
    // The running transform ends where it is: its end notification is posted.
    void EndRunning();
    void OrderOutNow(bool animate);
    void Destroy();
    void StopForMinimize();

    StateCallbacks callbacks_;
    bool visible_ = false;
    bool miniaturized_ = false;
    bool closed_ = false;
    bool wasVisibleBeforeMinimization_ = false;
    bool minimizePending_ = false;
    bool restorePending_ = false;
    Running running_ = Running::None;
};

} // namespace Glassier::Window
