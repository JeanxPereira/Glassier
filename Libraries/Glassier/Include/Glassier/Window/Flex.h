#pragma once

#include <Glassier/Runtime/Spring.h>
#include <Glassier/Types.h>
#include <Glassier/Window/TrafficLights.h>

#include <array>

// The flex interaction of one traffic light: the button grows when pressed, stretches when dragged and
// springs back with overshoot on release. Notes: SwiftUICore\FlexInteraction.md (the authority: the
// targets, the four springs, the gates), DesignLibrary\WindowControl.md (Behavior: Flex).
//
// The state produces the four numbers of the matrix (TrafficLightTransform); painting them is the
// painter's (TrafficLights.h). Time is explicit, as in the controller: Advance(seconds) before reading.
//
// How pointer events reach the gesture (AppKit\TrafficLights.md): a mouse press reaches it, the drags and
// the release do not (the button's tracking loop takes them), so with the mouse the controller begins and
// ends the flex and never drags it; Drag is for a touch press, whose moves do reach the gesture. Open in
// the notes: whether the gesture sees transformed coordinates. The positions given here are the
// untransformed window positions of the pointer events.
namespace Glassier::Window {

// The control's fixed size, w = h = 14 (Settings.windowControl's associatedDimension, and the placed size
// of the framed element).
Size FlexViewSize();

// The part of the drag that stays inside the view, per axis: with p the press point in view coordinates
// and d the drag offset from it, q = clamp(p + d, 0, size) and the result is q - p.
Point FlexInViewPart(Point pressInView, Point translation, Size size);

// The press target, both scales: (max(w, h) + liftScalePoints) / max(w, h).
double FlexLiftScale(Size size);

// The stretch of one axis for a drag offset `translation` of which `inView` stays inside the view;
// zero when the axis has no drag.
double FlexStretch(double translation, double inView);

// The target of the four springs (scaleX, scaleY, translateX, translateY). `gestureActive` is a held
// press; `translation` and `inView` are the drag offset and its in-view part. With reduce motion, or a
// size that is not positive, the target stays the identity.
TrafficLightTransform FlexTarget(bool gestureActive, Point translation, Point inView, Size size, bool reduceMotion);

// The response and damping ratio of the four springs; reduce motion changes them.
Runtime::SpringParameters FlexSpringParameters(bool reduceMotion);

class FlexState {
public:
    FlexState();

    // A press on an enabled button begins the gesture at `pointer` (window points); `frame` is the
    // button's 14 x 14 frame in the same space. Ignored while disabled.
    void Begin(Point pointer, const Rect& frame);

    // The pointer moved while held; the drag offset is measured from the press point. No effect when no
    // gesture is held.
    void Drag(Point pointer);

    // Release or cancel: the targets return to the identity; position and velocity are kept.
    void End();

    // A disabled button's modifier is the identity at once; disabling also ends a held gesture.
    void SetEnabled(bool enabled);

    // The accessibility reduce motion setting; off by default.
    void SetReduceMotion(bool reduceMotion);

    void Advance(double seconds);

    // The matrix of the current frame.
    TrafficLightTransform Transform() const;

    // The matrix the springs are heading for.
    TrafficLightTransform Target() const;

    bool Held() const { return held_; }

    // True while any of the four springs is unsettled.
    bool NeedsFrame() const;

private:
    void Retarget();

    std::array<Runtime::Spring, 4> springs_; // scaleX, scaleY, translateX, translateY
    bool enabled_ = true;
    bool reduceMotion_ = false;
    bool held_ = false;
    Point start_{};
    Point pointer_{};
    Rect frame_{};
};

} // namespace Glassier::Window
