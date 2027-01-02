#include <Glassier/Runtime/ScrollPhysics.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace Glassier::Components {

namespace {

//@re D AppKit __catesPositionAfterDuration
double RoundCalculation(double value) {
    // To the integer within 0.125, then away from zero by a half: ceil(v - 0.5) above zero, floor(v + 0.5) at and below it.
    const double nearest = std::round(value);
    if (std::abs(value - nearest) < 0.125) value = nearest;
    return value <= 0.0 ? std::floor(value + 0.5) : std::ceil(value - 0.5);
}

//@re D AppKit __NSStretchOfClipBoundsForDocumentFrame
double StretchOfOrigin(double position, double maxOffset) {
    // The clip bounds less their intersection with the document: how far the origin is past [0, maxOffset].
    if (position < 0.0) return position;
    if (position > maxOffset) return position - maxOffset;
    return 0.0;
}

} // namespace

//@own: Windows' wheel delta (120 to a notch) scaled by the lines a notch scrolls (seam WheelLines)
double WheelLinesOf(int wheelDelta, int linesPerNotch) {
    return static_cast<double>(wheelDelta) / 120.0 * static_cast<double>(linesPerNotch);
}

//@own: a delta that is not a whole number of notches comes from a precision device (seam PreciseWheel)
bool WheelIsPrecise(int wheelDelta) {
    return wheelDelta % 120 != 0;
}

//@re D AppKit -[NSScrollingBehaviorConcurrentVBL _scrollView:discreteScrollWithEvent:]
double DiscreteScrollDelta(double lines) {
    // The clip origin moves by -(scrollingDeltaY * verticalLineScroll) in a flipped view (the branch at 0x18a8f95c4 that negates).
    return -(lines * kScrollLineScroll);
}

//@re D AppKit -[_NSScrollingRubberbandFilter addDelta:velocity:]
double RubberbandStretch(double input, double length) {
    // The curve of the filter's vertical axis: length * (1 - 1 / (c * |pull| / length + 1)), signed as the pull; without a length
    // the stretch is the pull over 20 (the branch for a clipping size of 0 or less).
    if (length <= 0.0) return input / 20.0;
    const double magnitude = length * (1.0 - 1.0 / (kRubberbandHyperbolicCoefficient * std::abs(input) / length + 1.0));
    return input < 0.0 ? -magnitude : magnitude;
}

//@re D AppKit -[_NSScrollingRubberbandFilter addDelta:velocity:]
double RubberbandInput(double stretch, double length) {
    // The inverse the filter takes the stretch to before adding a delta: length * (1 / (1 - |stretch| / length) - 1) / c, 999 where
    // the stretch is the whole length (998.9999999999991 in the binary).
    if (length <= 0.0) return stretch * 20.0;
    const double share = std::abs(stretch) / length;
    const double hyperbola = share < 1.0 ? 1.0 / (1.0 - share) - 1.0 : 998.9999999999991;
    const double magnitude = length * hyperbola / kRubberbandHyperbolicCoefficient;
    return stretch < 0.0 ? -magnitude : magnitude;
}

//@re D AppKit __NSElasticDeltaForTimeDelta2
double ElasticDeltaForTimeDelta(double delta, double velocity, double seconds) {
    const double decay = std::exp(-(seconds * kRubberbandStiffness) / kRubberbandPeriod);
    const double clamped = std::max(-kScrollVelocityMax, std::min(velocity, kScrollVelocityMax));
    return decay * (delta + seconds * -clamped * kRubberbandAmplitude);
}

//@re D AppKit -[_NS1DVelocityFilter addDelta:withTimestamp:]
void ScrollVelocityFilter::AddDelta(double delta, double timestamp) {
    const double elapsed = timestamp - last_;
    if (elapsed > 0.2) {
        Reset();
        last_ = timestamp;
        return;
    }
    if (elapsed <= 0.0) {
        last_ = timestamp;
        return;
    }
    // The filter's own test is on the sign bits, the NaN of an empty average included (its sign bit is clear).
    if (delta != 0.0 && std::signbit(velocity_) != std::signbit(delta)) Reset();
    if (elapsed >= 0.002) {
        const double sample = delta / elapsed;
        velocity_ = std::isnan(velocity_) ? sample : velocity_ * (1.0 - 0.2) + 0.2 * sample;
        last_ = timestamp;
    }
}

//@re D AppKit -[_NS1DVelocityFilter reset]
void ScrollVelocityFilter::Reset() {
    last_ = std::numeric_limits<double>::max();
    velocity_ = std::numeric_limits<double>::quiet_NaN();
}

//@re D AppKit -[_NS1DVelocityFilter filteredVelocity]
double ScrollVelocityFilter::Filtered() const {
    return std::isnan(velocity_) ? 0.0 : velocity_;
}

//@re D AppKit -[_NS1DVelocityFilter resetIfOutOfDate:]
bool ScrollVelocityFilter::ResetIfOutOfDate(double timestamp) {
    if (!(timestamp - last_ > 0.2)) return false;
    Reset();
    return true;
}

//@re D AppKit -[_NSScrollingMomentumCatesCalculator calculateDestination]
MomentumCalculator::MomentumCalculator(double origin, double velocity, double maxOffset, double tolerance) : origin_(origin), velocity_(velocity) {
    // The time the end's give takes to settle: the first time in a bisection of [0, 1.5] where the give is under half a point
    // (__catesCalculateCachedProperties 0x18acfe720), after the time the end was met.
    const auto settle = [this](double originSign) {
        double low = 0.0;
        double width = 1.5;
        double high = 1.5;
        do {
            const double middle = width * 0.5 + low;
            if (std::abs(ElasticDeltaForTimeDelta(originSign * rubberOrigin_, rubberVelocity_, middle)) < 0.5) high = middle;
            else low = middle;
            width = high - low;
        } while (high - low > 0.01);
        return low + untilRubber_;
    };
    const double k = kMomentumConstant;
    const double edge = StretchOfOrigin(origin, maxOffset);
    if (std::abs(edge) >= tolerance) {
        // Lifted past the end: no travel, the end gives way from the stretch at the speed it was pulled; its settling time is taken on the curve
        // the position runs (the binary's estimate for a branch like this one has the stretch's sign the other way round, seam MomentumStretched).
        destination_ = origin - edge;
        destinationNatural_ = destination_;
        untilRubber_ = 0.0;
        rubberOrigin_ = edge;
        rubberVelocity_ = velocity;
        duration_ = settle(-1.0);
        return;
    }
    const double sign = std::signbit(velocity) ? -1.0 : 1.0;
    const double natural = RoundCalculation(origin + sign * (k * std::pow(std::abs(velocity) / (k * 4.0), 1.3333333333333333)));
    destinationNatural_ = natural;
    distance_ = std::abs(natural - origin);
    stop_ = std::pow(distance_ / k, 0.25);
    destination_ = natural;
    const double stretch = StretchOfOrigin(natural, maxOffset);
    if (std::abs(stretch) >= tolerance) {
        // The curve runs into the end: it is followed to the end, which then gives way at the speed the curve has there.
        destination_ = natural - stretch;
        untilRubber_ = stop_ - std::pow((distance_ - std::abs(destination_ - origin)) / k, 0.25);
        rubberOrigin_ = 0.0;
        rubberVelocity_ = sign * (k * 4.0 * std::pow(stop_ - untilRubber_, 3.0));
        duration_ = settle(1.0);
        return;
    }
    duration_ = stop_;
    if (stop_ > kMomentumLongestDuration) {
        // Cut where 2 s would take it, and the curve solved again for that distance at the same speed (__catesCalculateToReachDestination).
        const double cut = PositionAfter(kMomentumLongestDuration);
        const double length = std::abs(cut - origin);
        destination_ = cut;
        destinationNatural_ = cut;
        distance_ = length;
        if (length <= 0.5) {
            stop_ = 0.0;
            duration_ = 0.0;
            return;
        }
        const double speed = std::abs(velocity);
        const double solved = std::pow(speed / (std::pow(length, 0.75) * 4.0), 4.0);
        if (std::isnan(solved)) {
            stop_ = 0.0;
            duration_ = 0.0;
            return;
        }
        constant_ = solved;
        stop_ = std::pow(length / solved, 0.25);
        duration_ = stop_;
    }
}

// A shorter way is gone at the lift's speed with a harder deceleration; a longer one, or one the other way, at the speed it takes.
//@re D AppKit __catesCalculateToReachDestination
void MomentumCalculator::Reach(double destination) {
    const double way = destination - origin_, length = std::abs(way), natural = destinationNatural_ - origin_;
    destination_ = destinationNatural_ = destination;
    untilRubber_ = -1.0, distance_ = stop_ = duration_ = 0.0;
    if (length <= 0.5) return;
    if (way * natural >= 0.0 && length <= std::abs(natural))
        if (const double solved = std::pow(std::abs(velocity_) / (std::pow(length, 0.75) * 4.0), 4.0); solved > 0.0) constant_ = solved;
    distance_ = length;
    stop_ = duration_ = std::pow(length / Constant(), 0.25);
}

//@re D AppKit __catesPositionAfterDuration
double MomentumCalculator::PositionAfter(double seconds) const {
    if (IsRubberBandingAfter(seconds)) {
        const double give = RoundCalculation(ElasticDeltaForTimeDelta(-rubberOrigin_, rubberVelocity_, seconds - untilRubber_));
        return destination_ - give;
    }
    if (distance_ <= 0.0) return RoundCalculation(destination_);
    const double k = Constant();
    const double left = std::max(stop_ - seconds, 0.0);
    const double share = (distance_ - k * std::pow(left, 4.0)) / distance_;
    return origin_ + RoundCalculation(share * (destinationNatural_ - origin_));
}

//@re D AppKit -[_NSScrollingMomentumCatesCalculator velocityAfterDuration:]
double MomentumCalculator::VelocityAfter(double seconds) const {
    if (untilRubber_ < 0.0 || seconds < untilRubber_) return Constant() * 4.0 * std::pow(std::max(stop_ - seconds, 0.0), 3.0);
    const double since = seconds - untilRubber_;
    const double before = ElasticDeltaForTimeDelta(rubberOrigin_, rubberVelocity_, since);
    const double after = ElasticDeltaForTimeDelta(rubberOrigin_, rubberVelocity_, since + 0.001);
    return std::abs(after - before) / 0.001;
}

//@re D AppKit -[_NSScrollingMomentumCatesCalculator isRubberBandingAfterDuration:]
bool MomentumCalculator::IsRubberBandingAfter(double seconds) const {
    return seconds >= untilRubber_ && untilRubber_ >= 0.0;
}

//@own: the most the offset can be: the content past the viewport, 0 when it fits
double ScrollPhysics::End() const {
    return std::max(content_ - viewport_, 0.0);
}

//@own: the geometry of the scroll view; the offset is held to it
void ScrollPhysics::SetGeometry(double viewport, double content) {
    viewport_ = viewport;
    content_ = content + top_;
    offset_ = std::clamp(offset_, 0.0, End());
}

//@own: a direct offset (a test, a dump), held to the content, with no stretch
void ScrollPhysics::SetOffset(double offset) { Hold(offset + top_); }

// What shows stays where it is: the place it goes back to is another.
//@own: the inset of a UIScrollView as its refresh control has it
void ScrollPhysics::SetTop(double top) {
    const double by = top - std::exchange(top_, top), at = At() + by;
    if (by == 0.0) return;
    content_ += by, approach_.reset(), overflow_ = 0.0;
    Place(at);
    if (coast_) coast_->Adjust(by, End());
    if (momentum_) momentum_.emplace(at, momentum_->VelocityAfter(std::max(advanced_ - momentumStart_, 0.0)), End(), pointsPerPixel_), momentumStart_ = advanced_;
}

//@own: an animated change of the inset: the way is over what would be a stretch without it
void ScrollPhysics::ReleaseTop(double seconds, const Runtime::ValueAnimation& animation) {
    SetTop(0.0);
    momentum_.reset(), coast_.reset();
    const double from = At();
    approach_ = Approach{from, std::clamp(from, 0.0, End()), seconds, Runtime::AnimatedValue(0.0), std::nullopt, std::nullopt};
    approach_->value->SetTarget(1.0, animation);
}

//@own: a place at once, with no stretch
void ScrollPhysics::Hold(double offset) {
    approach_.reset(), momentum_.reset(), coast_.reset();
    offset_ = std::clamp(offset, 0.0, End());
    stretch_ = 0.0;
    overflow_ = 0.0;
}

//@own: see the header; the content's own length comes with the next SetGeometry
void ScrollPhysics::Adjust(double delta) {
    content_ += delta;
    offset_ = std::clamp(offset_ + delta, 0.0, End());
    if (approach_) approach_->from += delta, approach_->to += delta;
    if (approach_ && approach_->glides) approach_->value.emplace(offset_), approach_->value->SetTarget(approach_->to, Runtime::ValueAnimation::Spring(0.24, 1.0));
    if (coast_) coast_->Adjust(delta, End());
    if (!momentum_) return;
    const double velocity = momentum_->VelocityAfter(std::max(advanced_ - momentumStart_, 0.0));
    momentum_.emplace(offset_ + stretch_, velocity, End(), pointsPerPixel_), momentumStart_ = advanced_;
}

//@own: a discrete event moves the offset by DiscreteScrollDelta, held to the content (_scrollTo:animate:NO), and ends a stretch
void ScrollPhysics::ScrollLines(double lines) {
    approach_.reset(), momentum_.reset(), coast_.reset();
    stretch_ = 0.0;
    overflow_ = 0.0;
    offset_ = std::clamp(offset_ + DiscreteScrollDelta(lines), 0.0, End());
}

// A Mac's wheel sends small lines many times, which AppKit does not animate; Windows sends three at once for a notch, and the content would jump.
//@own: what is left of the notches before goes on into the new ones
void ScrollPhysics::GlideLines(double lines) { GlideTo((approach_ && approach_->glides ? approach_->to : offset_) + DiscreteScrollDelta(lines)); }

//@own: one that glides turns to the new place as fast as it goes
void ScrollPhysics::GlideTo(double to) {
    to = std::clamp(to, 0.0, End());
    if (!approach_ || !approach_->glides) {
        Hold(offset_);
        approach_ = Approach{offset_, to, 0.0, Runtime::AnimatedValue(offset_), std::nullopt, std::nullopt, true};
    }
    approach_->to = to, approach_->value->SetTarget(to, Runtime::ValueAnimation::Spring(0.24, 1.0));
}

// Held to the content, as a wheel with notches; what is left of a glide goes on into it.
//@re D AppKit -[NSScrollingBehaviorConcurrentVBL _scrollView:smoothScrollWithEvent:]
void ScrollPhysics::ScrollSmooth(double points) {
    if (approach_ && approach_->glides) return GlideTo(approach_->to + points);
    Hold(offset_ + points);
}

//@own: the vertical axis of the rubber band filter's addDelta:velocity: over the offset and the stretch (the filter's horizontal axis, the direction lock and the pixel rounding are not carried)
void ScrollPhysics::Pull(double points) {
    approach_.reset(), coast_.reset();
    const double delta = points + overflow_;
    overflow_ = 0.0;
    if (stretch_ == 0.0) {
        const double target = offset_ + delta;
        if (target >= 0.0 && target <= End()) {
            offset_ = target;
            return;
        }
        // The part up to the end scrolls; the rest is the pull.
        const double edge = delta > 0.0 ? End() : 0.0;
        const double rest = target - edge;
        offset_ = edge;
        if (!elastic_) return;
        if (std::abs(rest) < kRubberbandMinimumDeltaBeforeStretch) {
            overflow_ = rest;
            return;
        }
        stretch_ = RubberbandStretch(rest, viewport_);
        return;
    }
    // Stretched: the pull behind the stretch, plus the delta; across zero the stretch is gone and the rest scrolls.
    const double pull = RubberbandInput(stretch_, viewport_) + delta;
    const bool crossed = (pull < 0.0) != (stretch_ < 0.0) || std::abs(pull) < 1.0e-9;
    if (crossed) {
        stretch_ = 0.0;
        offset_ = std::clamp(offset_ + pull, 0.0, End());
        return;
    }
    stretch_ = RubberbandStretch(pull, viewport_);
}

//@own: the fingers touch: a momentum or a snap back running stops where it is (a new gesture takes the view over), and the velocity restarts
void ScrollPhysics::BeginGesture(double now) {
    if (momentum_ || coast_) Advance(now);
    approach_.reset(), momentum_.reset(), coast_.reset();
    gesture_ = true;
    velocity_.Reset();
}

//@own: the fingers move: the stream feeds the velocity filter and the view follows by the rubber band filter's rule
void ScrollPhysics::ScrollGesture(double points, double now) {
    if (momentum_) Advance(now);
    momentum_.reset();
    gesture_ = true;
    velocity_.AddDelta(points, now);
    Pull(points);
}

//@own: the fingers lift: the momentum calculator takes the origin and the velocity read (none after a pause of over 0.2 s) and runs from this time
void ScrollPhysics::EndGesture(double now) {
    gesture_ = false;
    velocity_.ResetIfOutOfDate(now);
    const double speed = velocity_.Filtered();
    overflow_ = 0.0;
    if (speed == 0.0 && stretch_ == 0.0) return;
    momentum_.emplace(offset_ + stretch_, speed, End(), pointsPerPixel_);
    momentumStart_ = now, liftVelocity_ = speed;
}

//@own: a position past an edge is that edge and a stretch
void ScrollPhysics::Place(double position) { offset_ = std::clamp(position, 0.0, End()), stretch_ = elastic_ ? position - offset_ : 0.0; }

//@own: a new touch stops what was moving where it is
void ScrollPhysics::BeginTouch(double now) {
    BeginGesture(now);
    overflow_ = 0.0;
    finger_.Reset(), finger_.Add(0.0, now);
}

// The way past an edge is the one behind what shows of it, and the finger's added.
//@re D UIKitCore -[UIScrollView _rubberBandOffsetForOffset:maxOffset:minOffset:range:outside:]
void ScrollPhysics::ScrollTouch(double points, double now) {
    gesture_ = true;
    finger_.Add(points, now);
    const double to = offset_ + (stretch_ != 0.0 ? RubberbandInput(stretch_, viewport_) : 0.0) + points, edge = std::clamp(to, 0.0, End());
    offset_ = edge, stretch_ = elastic_ && to != edge ? RubberbandStretch(to - edge, viewport_) : 0.0;
}

//@own: what goes on from a lift, with no speed when it was too slow: then only an edge pulls it back
void ScrollPhysics::EndTouch(bool goesOn, double now) {
    gesture_ = false;
    liftVelocity_ = goesOn ? finger_.At(now) : 0.0;
    if (liftVelocity_ == 0.0 && stretch_ == 0.0) return;
    coast_.emplace(At(), liftVelocity_, End(), elastic_), momentumStart_ = now;
}

//@re D UIKitCore -[UIScrollView _endPanNormal:]
bool TouchGoesOn(double across, double down) {
    constexpr double kSlowest = 0.0625;   // the square of points a millisecond
    return (across * across + down * down) / 1.0e6 >= kSlowest;
}

//@own: a lift with no speed has a momentum to it too
void ScrollPhysics::Retarget(double destination, double now) {
    if (stretch_ != 0.0) return;
    destination += top_;
    if (coast_) return coast_->Reach(destination);
    if (!momentum_) momentum_.emplace(offset_, 0.0, End(), pointsPerPixel_), momentumStart_ = now, liftVelocity_ = 0.0;
    momentum_->Reach(destination);
}

// The place at the lift decides with the speed, not the one the speed would end at.
//@re D UIKitCore -[UIScrollView _prepareToPageWithHorizontalVelocity:verticalVelocity:nudgingBoundsWithVelocity:performExtraPageIfPastPagingBoundary:]
void ScrollPhysics::Page(double width, double now) {
    constexpr double kTurns = 300.0;
    if (viewport_ <= 0.0) return;
    const double at = Position() / viewport_, speed = LiftVelocity();
    const double page = speed > kTurns ? std::ceil(at) : speed < -kTurns ? std::floor(at) : std::floor(at + 0.5);
    const double to = std::clamp(page * viewport_ + top_, 0.0, End());
    if (!coast_ && to == At()) return;
    momentum_.reset();
    coast_.emplace(At(), speed, End(), elastic_), momentumStart_ = now;
    coast_->Page(to, width);
}

//@own: see the header
void ScrollPhysics::ComeFrom(double from, double seconds, const std::optional<Runtime::ValueAnimation>& animation) {
    const double to = offset_;
    SetOffset(from);
    approach_ = Approach{offset_, to, seconds, std::nullopt, std::nullopt, std::nullopt};
    if (animation) approach_->value.emplace(0.0), approach_->value->SetTarget(1.0, *animation);
}

// NSScrollAnimationSpeed's thousand points a second, and NSScrollAnimationMaxDuration.
//@re D AppKit -[NSScrollAnimationHelper _durationFromDelta:]
double ScrollPhysics::SecondsFor(double distance) { return std::min(std::abs(distance) / 1000.0, 0.2); }

namespace {

// NSAnimationEaseInOut's value is the square of a sine (0x18a5e2cf8).
//@re D AppKit -[NSScrollAnimationHelper _valueForProgress:]
double EaseInOut(double progress) {
    const double s = std::sin(std::max(progress, 0.0) * std::numbers::pi * 0.5);
    return s * s;
}

} // namespace

// A change on the way keeps how fast it goes: past the middle it is as far before it. The start is the one that has it where it is now.
//@re D AppKit -[NSScrollAnimationHelper changeDestinationToPoint:]
void ScrollPhysics::GoTo(double to) {
    to = std::clamp(to + top_, 0.0, End());
    if (to == (approach_ ? approach_->to : offset_)) return;
    if (approach_ && !approach_->value && approach_->began && approach_->seconds > 0.0) {
        Approach& a = *approach_;
        const double done = std::clamp((*a.last - *a.began) / a.seconds, 0.0, 1.0), progress = done <= 0.5 ? done : 1.0 - done, value = EaseInOut(progress);
        a.seconds = SecondsFor(to - offset_) / (1.0 - progress);
        a.began = *a.last - progress * a.seconds;
        a.from = (offset_ - to * value) / (1.0 - value), a.to = to;
        return;
    }
    const double from = offset_;
    Hold(to);
    ComeFrom(from - top_, SecondsFor(to - from), std::nullopt);
}

//@own: the way that is under way at `now`, by its own animation or by the scroll's
void ScrollPhysics::StepApproach(double now) {
    Approach& a = *approach_;
    if (!a.began) a.began = a.last = now;
    const double since = now - std::exchange(*a.last, now);
    double part = 1.0;
    bool done = true;
    if (a.value) {
        a.value->Advance(std::max(since, 0.0));
        part = a.value->Value(), done = a.value->Settled();
    } else if (const double progress = a.seconds > 0.0 ? (now - *a.began) / a.seconds : 1.0; progress < 1.0) {
        part = EaseInOut(progress), done = false;
    }
    Place(done ? std::clamp(a.to, 0.0, End()) : a.glides ? std::clamp(std::round(part / pointsPerPixel_) * pointsPerPixel_, 0.0, End()) : a.from + (a.to - a.from) * part);
    if (done) approach_.reset();
}

//@own: the clock: runs what moves the offset
void ScrollPhysics::Advance(double now) {
    advanced_ = now;
    if (approach_) return StepApproach(now);
    if (coast_) {
        coast_->Advance(now - momentumStart_);
        Place(coast_->Position());
        if (coast_->Done()) stretch_ = 0.0, coast_.reset();
        return;
    }
    if (momentum_) {
        const double elapsed = std::max(0.0, now - momentumStart_);
        double position = momentum_->PositionAfter(elapsed);
        const bool done = elapsed >= momentum_->DurationUntilStop();
        if (done) position = momentum_->DestinationOrigin();
        offset_ = std::clamp(position, 0.0, End());
        stretch_ = done || !elastic_ ? 0.0 : position - offset_;
        if (done) momentum_.reset();
        return;
    }
}

} // namespace Glassier::Components
