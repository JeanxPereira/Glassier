#pragma once

#include <Glassier/Runtime/AnimatedValue.h>
#include <Glassier/Runtime/TouchDeceleration.h>

#include <limits>
#include <optional>

// The physics of a vertical scroll view, AppKit's (NSScrollView's behaviours, AppKit 26B131), for a ScrollView whose content is
// taller than its viewport. What is read:
//   the wheel         -[NSScrollingBehaviorConcurrentVBL _scrollView:discreteScrollWithEvent:] (0x18a8f95c4): a wheel event without
//                     precise deltas moves the clip origin by scrollingDeltaY * verticalLineScroll, against the delta in a flipped
//                     view, held to the content (_scrollTo:animate:NO); verticalLineScroll is _vLineAmt, 10.0 (-[NSScrollView
//                     initWithFrame:] 0x18a56fc70, beside _hLineAmt, _hPageAmt and _vPageAmt).
//   the fine wheel    -[NSScrollingBehaviorConcurrentVBL scrollView:scrollWheelWithEvent:] (0x18a6325fc) gives a precise event without a phase to
//                     _scrollView:smoothScrollWithEvent: (0x18a632b28), which moves the clip origin by the delta and holds it to the content
//                     (_scrollTo:animate:NO): only a gesture stretches an end.
//   the stretch       -[_NSScrollingRubberbandFilter addDelta:velocity:] (0x18aca3cd8): a pull past an end is held back until its
//                     delta reaches NSScrollViewRubberbandMinimumRequiredDeltaBeforeStretch (10.0, 0x18b1d1024), then the stretch
//                     is length * (1 - 1 / (c * pull / length + 1)) with c the filter's hyperbolicCoefficient (0.55: the double
//                     at 0x18B7EFA28; the dynamicDampeningThreshold beside it, at 0x18B7EFA20, is 0, which takes the branch
//                     without dampening); a pull back runs the same curve inverted (999 caps 1 / (1 - stretch / length) - 1).
//   the snap back     __NSElasticDeltaForTimeDelta2 (0x18ae6c204): exp(-t * stiffness / period) * (delta + t * v * amplitude), with
//                     NSScrollViewRubberbandStiffness 20.0 (0x18b1d0fa4), NSScrollViewRubberbandPeriod 1.6 and
//                     NSScrollViewRubberbandAmplitude 0.31 (the defaults in 0x18ae6c204) and v the velocity clamped to
//                     +-NSScrollViewScrollVelocityMax 20000.0 (0x18b1d0f60); the snap ends when the stretch is under a point
//                     (the block of -[NSScrollingBehaviorLegacy _startSnapBackAnimationForScrollView:velocity:] 0x18b1d2f34).
//   the gesture      -[_NSScrollingConcurrentScrollWheelEventMonitor _monitorEvent:] (0x18b0112f0) feeds each phase-carrying event's delta to
//                     -[_NS1DVelocityFilter addDelta:withTimestamp:] (0x18a636360: an average of weight 0.2 of delta over time, reset by a gap
//                     over 0.2 s or a turn of direction, samples under 2 ms apart ignored); when the gesture ends (phase 8)
//                     -[NSScrollingBehaviorConcurrentVBL _animateFreeMomentum] (0x18a8fab24) builds a _NSScrollingMomentumCalculator
//                     (+allocWithZone: 0x18acfd73c; the Cates calculator by default) from the clip origin and the filtered velocity and
//                     animates it from the time the gesture ended; the system's own momentum events are not what moves the view.
//   the momentum      -[_NSScrollingMomentumCatesCalculator calculateDestination] (0x18acfe284), __catesCalculateCachedProperties (0x18acfe720),
//                     __catesPositionAfterDuration (0x18acfe8a4), __catesCalculateToReachDestination (0x18acfebc4): the destination is
//                     k (|v| / 4k)^(4/3) from the origin (k is NSScrollingBehaviorMomentumConstant, 1000), the stop takes (d / k)^(1/4) seconds,
//                     the distance covered at t is (d - k (T - t)^4) / d of d, the speed 4 k (T - t)^3; a destination past the document ends at
//                     the edge and the edge gives way on __NSElasticDeltaForTimeDelta2's curve with the speed it was met at; a flick that
//                     would last over 2 s ends where 2 s would take it, the curve solved again for that distance at the same speed.
// What is not, each named where it is taken:
//   WheelLines            how many lines a wheel notch is: macOS's acceleration and the user's scroll speed produce scrollingDeltaY;
//                         the demo takes Windows' lines per notch (SPI_GETWHEELSCROLLLINES, 3 by default).
//   PreciseWheel          a wheel message whose delta is not a multiple of 120 is a precise one (hasPreciseScrollingDeltas) without a gesture phase.
//   MomentumStretched     lifted while stretched, the snap back runs from the stretch with the filtered velocity on __NSElasticDeltaForTimeDelta2's
//                         curve (the rub-only branch of calculateDestination, its stretch measured on the clip origin); how the calculator is fed
//                         when the origin is already past the edge is not read.
//   MomentumTolerance     the calculator's tolerance is the points per pixel (_NSScrollingConcurrentConstantData); the demo gives 1 / scale.
//   MomentumBas           _NSScrollingMomentumBasCalculator (the touch calculator, NSScrollBehaviorAnimationType 1) and _fastScrollMultiplier are not ported.
//   RubberbandRounding    the filter rounds a stretch to the pixel (floor and ceil by the direction of the pull); not carried.
namespace Glassier::Components {

// NSScrollView's verticalLineScroll default (-[NSScrollView initWithFrame:] 0x18a56fc70).
inline constexpr double kScrollLineScroll = 10.0;
// NSScrollViewRubberbandStiffness (0x18b1d0fa4), NSScrollViewRubberbandMinimumRequiredDeltaBeforeStretch (0x18b1d1024),
// NSScrollViewScrollVelocityMax (0x18b1d0f60).
inline constexpr double kRubberbandStiffness = 20.0;
inline constexpr double kRubberbandMinimumDeltaBeforeStretch = 10.0;
inline constexpr double kScrollVelocityMax = 20000.0;
// The defaults of NSScrollViewRubberbandAmplitude and NSScrollViewRubberbandPeriod (__NSElasticDeltaForTimeDelta2 0x18ae6c204).
inline constexpr double kRubberbandAmplitude = 0.31;
inline constexpr double kRubberbandPeriod = 1.6;
// _NSScrollingRubberbandFilter's hyperbolicCoefficient (0x18B7EFA28).
inline constexpr double kRubberbandHyperbolicCoefficient = 0.55;

// NSScrollingBehaviorMomentumConstant's default (__catesCalculateCachedProperties 0x18acfe720).
inline constexpr double kMomentumConstant = 1000.0;
// The longest a momentum lasts before its destination is cut (-[_NSScrollingMomentumCatesCalculator calculateDestination] 0x18acfe284).
inline constexpr double kMomentumLongestDuration = 2.0;

// A wheel message's delta (120 to a notch) in lines, given the lines a notch scrolls.
double WheelLinesOf(int wheelDelta, int linesPerNotch);
// Whether a wheel message's delta is a precise one (not a whole number of notches).
bool WheelIsPrecise(int wheelDelta);
// The change of the clip origin a discrete event of `lines` (positive: the wheel away from the user) makes, in a flipped view.
double DiscreteScrollDelta(double lines);
// The stretch a pull of `input` points past an end makes in a viewport of `length`, signed as the pull.
double RubberbandStretch(double input, double length);
// The pull that makes a stretch (RubberbandStretch's inverse).
double RubberbandInput(double stretch, double length);
// The stretch `seconds` into a snap back that began at `delta` with `velocity`.
double ElasticDeltaForTimeDelta(double delta, double velocity, double seconds);

// -[_NS1DVelocityFilter addDelta:withTimestamp:] (0x18a636360): the velocity of a stream of deltas, an average of weight 0.2.
class ScrollVelocityFilter {
public:
    // A delta (points) at a timestamp (seconds).
    void AddDelta(double delta, double timestamp);
    void Reset();
    // The average, 0 when there is none.
    double Filtered() const;
    // Whether `timestamp` is over 0.2 s after the last sample; resets when it is.
    bool ResetIfOutOfDate(double timestamp);

private:
    double last_ = 0.0;
    double velocity_ = std::numeric_limits<double>::quiet_NaN();
};

// _NSScrollingMomentumCatesCalculator for a vertical axis: where a view lifted at `origin` with `velocity` (points a second, the
// offset's direction) coasts to in a document that scrolls [0, maxOffset], and the way there.
class MomentumCalculator {
public:
    MomentumCalculator(double origin, double velocity, double maxOffset, double tolerance);
    // The position `seconds` after the lift: along the curve, then (past the end) the end's give and return.
    double PositionAfter(double seconds) const;
    double VelocityAfter(double seconds) const;
    double DurationUntilStop() const { return duration_; }
    double DestinationOrigin() const { return destination_; }
    bool IsRubberBandingAfter(double seconds) const;
    // The same lift to a destination inside the document in place of its own.
    void Reach(double destination);

private:
    double Constant() const { return constant_ > 0.0 ? constant_ : kMomentumConstant; }
    double origin_ = 0.0;
    double velocity_ = 0.0;
    double destination_ = 0.0;         // where the momentum ends (the edge when it runs past)
    double destinationNatural_ = 0.0;  // where the curve would go without the edge
    double constant_ = 0.0;            // the deceleration constant, solved again when the destination is cut
    double distance_ = 0.0;            // |destinationNatural_ - origin_|
    double stop_ = 0.0;                // the natural duration (distance_ / k)^(1/4)
    double duration_ = 0.0;
    double untilRubber_ = -1.0;
    double rubberOrigin_ = 0.0;
    double rubberVelocity_ = 0.0;
};

// Whether a finger's lift with these speeds, in points a second, leaves the content moving.
bool TouchGoesOn(double across, double down);

// The scroll position of one vertical scroll view: the offset held to the content, the stretch past an end, the snap back.
class ScrollPhysics {
public:
    // The viewport's and the content's heights; the offset is held to what they allow.
    void SetGeometry(double viewport, double content);
    // The offset set directly, held to the content; the stretch is dropped.
    void SetOffset(double offset);
    // The content above what shows grew by `delta`: the offset goes with it, and a momentum goes on from there.
    void Adjust(double delta);
    // A discrete event: `lines` positive when the wheel turns away from the user (the content moves down).
    void ScrollLines(double lines);
    // The same as a wheel with notches gives it, each worth many lines at once: the content glides to where the notches add up to.
    void GlideLines(double lines);
    // A precise event: `points` positive when the content is to move up (the offset grows), with no gesture: it never stretches an end.
    void ScrollSmooth(double points);
    // The fingers touch (phase Began or MayBegin): a momentum or a snap back stops where it is.
    void BeginGesture(double now);
    // The fingers move: `points` as ScrollSmooth's, at host time `now` in seconds, and the velocity is read from the stream.
    void ScrollGesture(double points, double now);
    // The fingers lift (phase Ended): the momentum of the velocity read, or the snap back from a stretch.
    void EndGesture(double now);
    // Just after EndGesture: where it is going, and how fast it was let go; and another place to go to (scrollViewBeganMomentum:withVelocity:targetContentOffset:).
    double Destination() const { return (coast_ ? coast_->Destination() : momentum_ ? momentum_->DestinationOrigin() : At()) - top_; }
    double LiftVelocity() const { return momentum_ || coast_ ? liftVelocity_ : 0.0; }
    void Retarget(double destination, double now);
    // Or to the start of a page, as UIScrollView.isPagingEnabled has it: the next one over 300 points a second, else the nearest. `width` is the scroll view's, on either axis.
    void Page(double width, double now);
    // A finger on a screen, and how it lets go: an iPhone's (TouchDeceleration.h) in place of the three above. It stretches an end from the first point on.
    void BeginTouch(double now);
    void ScrollTouch(double points, double now);
    // Points a second at the lift. Whether it goes on is decided for both axes together (TouchGoesOn).
    double TouchSpeed(double now) const { return finger_.At(now); }
    void EndTouch(bool goesOn, double now);
    // Whether an end gives way to a pull; it does unless told.
    void SetElastic(bool elastic) { elastic_ = elastic; }
    bool Coasting() const { return momentum_.has_value() || coast_.has_value() || (stretch_ != 0.0 && !gesture_) || Gliding(); }
    // The points a second the points per pixel (1 / scale) of the calculator's tolerance; 1 until set.
    void SetPointsPerPixel(double pointsPerPixel) { pointsPerPixel_ = pointsPerPixel; }
    // The host's clock: runs a momentum, and the snap back at its end.
    void Advance(double now);
    // From an offset to where it is now, in `seconds` as an NSScrollAnimationHelper goes, or by an animation's own value; any input, or another
    // offset, ends it on the way.
    void ComeFrom(double from, double seconds, const std::optional<Runtime::ValueAnimation>& animation);
    bool Approaching() const { return approach_.has_value() && !approach_->glides; }
    bool Gliding() const { return approach_.has_value() && approach_->glides && approach_->to != offset_; }
    // To an offset as an NSScrollAnimationHelper goes: a second for each 1000 points, 0.2 at most. One on its way goes on to the new offset
    // from as far as it is.
    void GoTo(double to);
    // Where it is on its way to, or is.
    double Heading() const { return (approach_ ? approach_->to : offset_) - top_; }
    // The seconds that way takes over a distance.
    static double SecondsFor(double distance);
    // Room over the content that it rests under, as a refresh's (UIScrollView.contentInset): the least offset is so much under 0. What shows stays.
    void SetTop(double top);
    // The room is gone, and the content goes back from where it was under it.
    void ReleaseTop(double seconds, const Runtime::ValueAnimation& animation);
    double Top() const { return top_; }
    // The offset held to [0, content - viewport].
    double Offset() const { return offset_ - top_; }
    // The stretch past an end: negative above the top, positive below the end.
    double Stretch() const { return stretch_; }
    // What the content is drawn at: the offset and the stretch.
    double Position() const { return At() - top_; }
    // The most the offset can be.
    double MaxOffset() const { return End() - top_; }
    // Whether the stretch is held or snapping back, so the frames go on.
    bool Animating() const { return stretch_ != 0.0 || momentum_.has_value() || coast_.has_value() || approach_.has_value(); }
    // Whether the fingers are down.
    bool Gesturing() const { return gesture_; }

private:
    struct Approach {
        double from, to, seconds;   // `from` may lie outside the content
        std::optional<Runtime::AnimatedValue> value;   // from 0 to 1, for an animation of its own
        std::optional<double> began, last;
        bool glides = false;   // the wheel's: the value is the offset itself
    };

    // Inside, every place counts from the room's top.
    double At() const { return offset_ + stretch_; }
    double End() const;
    void Hold(double offset);
    void StepApproach(double now);
    void Place(double position);
    void Pull(double points);
    void GlideTo(double to);

    double viewport_ = 0.0;
    double content_ = 0.0;     // with the room over it
    double top_ = 0.0;
    std::optional<Approach> approach_;
    double offset_ = 0.0;
    double stretch_ = 0.0;
    double overflow_ = 0.0;
    bool gesture_ = false;
    double pointsPerPixel_ = 1.0;
    ScrollVelocityFilter velocity_;
    std::optional<MomentumCalculator> momentum_;
    TouchVelocity finger_;
    std::optional<TouchDeceleration> coast_;   // from momentumStart_ on, as momentum_
    double momentumStart_ = 0.0, advanced_ = 0.0, liftVelocity_ = 0.0;
    bool elastic_ = true;
};

} // namespace Glassier::Components
