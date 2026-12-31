#pragma once

#include <Glassier/Types.h>

#include <optional>

// The zoom of the template window: what the green button does to the frame, and the animated frame
// change that carries it out. Notes: AppKit\WindowBehavior.md "Zoom" and "Animated frame change".
// Frames are in the unit the caller works in (the host passes device pixels, top-left origin, y down);
// the lengths of the note (the 10.0 tolerance, the 20.0 inset, the 100 in the duration, the 0.01 and
// 0.125 of the snapping) are applied to that unit as they stand. Time is explicit: the caller passes
// the clock's seconds.
namespace Glassier::Window {

// The window animation velocity: 150 divided by the NSWindowResizeTime default of 0.2.
double ZoomAnimationVelocity();

// How long the animation from `from` to `to` runs: min(0.35, ln(max(|dx|, |dy|, |dw|, |dh|) / 100 + 1) * 181 / velocity).
// 0 when the frames are equal. (The note's factor 0.65 applies while a window is snapping, which a zoom is not.)
double ZoomAnimationDuration(const Rect& from, const Rect& to);

// The eased value of the elapsed fraction t of the duration: sin(t * pi / 2)^2, t clamped to [0, 1].
double ZoomEase(double t);

// A near edge as the animation snaps it: round(v + 0.01) when v + 0.01 is within 0.125 of it, else floor(v + 0.01).
double ZoomSnapNearEdge(double v);

// A far edge as the animation snaps it: round(v - 0.01) when v - 0.01 is within 0.125 of it, else ceil(v - 0.01).
double ZoomSnapFarEdge(double v);

// The frame at the eased value `eased` (0 to 1) between `from` and `to`: origin and far edge interpolated linearly, each snapped.
Rect ZoomFrameAt(const Rect& from, const Rect& to, double eased);

// Whether `frame` is the standard frame: within 10.0 on x, y, width and height.
bool ZoomIsZoomed(const Rect& frame, const Rect& standard);

// The frame the second click goes back to: `saved` (the frame the window had before it was zoomed), or
// when that is empty or has the standard size, the standard frame 20.0 smaller in width and height with its top-left corner kept.
Rect ZoomOutFrame(const Rect& saved, const Rect& standard);

// What the host does for one frame of the zoom.
struct ZoomStep {
    Rect frame;          // the frame to give the window
    bool leaveMaximized; // the window leaves the system's maximized state before it takes `frame`
    bool enterMaximized; // the window enters the system's maximized state, its zoomed frame being `frame`
    bool shadowVisible;  // the shadow window shows (and is painted) with this frame
    bool finished;       // the zoom ends with this frame
};

// The state of a zoom: Idle, or an animation toward the standard frame (In) or toward the saved one
// (Out). The window is in the system's maximized state while Idle after an In: an In enters it with its
// last frame and an Out leaves it with its first, so the shadow is hidden exactly in that state.
class ZoomController {
public:
    enum class Phase { Idle, In, Out };

    // One click of the zoom button. `current` is the window's frame now, `standard` the work area,
    // `maximized` the system's maximized state, `restore` the frame the window has outside that state,
    // `animate` false when the frame is to change at once (Reduce Motion, window not visible). A click
    // while a zoom runs reverses it from the frame it has reached. Returns the first step; Step goes on.
    ZoomStep Begin(const Rect& current, const Rect& standard, bool maximized, const Rect& restore, bool animate, double now);

    // The next frame at `now`, none when Idle.
    std::optional<ZoomStep> Step(double now);

    // Ends the zoom where it is (the system took over: a minimize, a size or move loop, a maximize or restore of its own).
    void Cancel();

    Phase CurrentPhase() const { return phase_; }
    bool Active() const { return phase_ != Phase::Idle; }
    // The last frame the zoom gave out.
    const Rect& LastFrame() const { return last_; }
    // The frame a zoom back goes to, kept while a zoom runs.
    const Rect& SavedFrame() const { return saved_; }

private:
    ZoomStep Start(Phase phase, const Rect& from, const Rect& target, bool leaveMaximized, bool animate, double now);

    Phase phase_ = Phase::Idle;
    Rect from_{}, target_{}, saved_{}, last_{}, standard_{};
    double start_ = 0.0, duration_ = 0.0;
};

} // namespace Glassier::Window
