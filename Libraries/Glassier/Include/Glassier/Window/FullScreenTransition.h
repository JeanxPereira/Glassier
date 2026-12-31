#pragma once

#include <Glassier/Types.h>

// The full-screen transition AppKit draws itself (Notes: AppKit\FullScreen.md "The transition AppKit draws"): a clear overlay over
// the screen holds a "before" snapshot of the window and an "after" snapshot of it in its new state. Both move from where the window
// was to where it goes on (0.25, 0, 0, 1) over D while the after snapshot fades in over D / 2 on (0, 1, 1, 1); reduced, a linear
// cross-fade over D in place, the after snapshot below. A snapshot of a window with a shadow holds the shadow: it is the window's
// frame grown by its margins, and its shadow delta scales with the frame. Rectangles are screen points, y down.
namespace Glassier::Window {

// A CAMediaTimingFunction's control points (x1, y1, x2, y2).
struct TimingCurve {
    double x1, y1, x2, y2;
};

// The curve's y at x, the parameter solved for x to `epsilon`.
double EvaluateTimingCurve(const TimingCurve& curve, double x, double epsilon);

// _NSFullScreenTransitionDuration(): the duration when the Dock gives none, the case on Windows.
//@re D AppKit __NSFullScreenTransitionDuration
inline constexpr double FullScreenTransitionDuration = 0.5;

struct TransitionLayer {
    Rect frame;
    double opacity = 1.0;
};

struct TransitionFrame {
    TransitionLayer before, after;
    bool afterBelow = false; // the after snapshot is under the before one (the reduced cross-fade)
};

class FullScreenTransition {
public:
    // `from` and `to` are the window's frames before and after; `fromShadow` and `toShadow` the margins of each snapshot around its
    // frame (empty for a window in full screen, which has no shadow).
    FullScreenTransition(bool enter, bool reduced, Rect from, Margins fromShadow, Rect to, Margins toShadow, double duration);
    TransitionFrame At(double seconds) const;
    bool Done(double seconds) const;
    bool Enter() const { return enter_; }

private:
    bool enter_, reduced_;
    Rect beforeStart_, beforeEnd_, afterStart_, afterEnd_;
    double duration_;
};

} // namespace Glassier::Window
