#include "SwipeModel.h"

#include <Glassier/Runtime/AnimatedValue.h>

#include <algorithm>
#include <cmath>

namespace Glassier::Components {

namespace {

//@re D AppKit ___58-[NSTableRowData _trackSwipeWithScrollEvent:usingHandler:]_block_invoke
constexpr double kStiffness = 0.4, kPastEnd = 0.25;   // NSTableViewSwipeStiffnessFactor, _NSEventSwipeStiffnessFactor
//@re D AppKit -[NSTableRowData _trackSwipeFromEvent:]
constexpr double kToEndDestructive = 350.0, kToEnd = 230.0, kLeastToEnd = 20.0;
//@re D AppKit -[NSTableRowData _setSwipeConsumePercentageWithRowActionIsTouch:isDestructive:totalDistanceToTrack:visualPositionToShowConsumeAsPercentage:]
constexpr double kConsumeDestructive = 0.8, kConsume = 0.525, kPastButtons = 15.0;
//@re D AppKit ___39-[NSTableRowData _trackSwipeFromEvent:]_block_invoke
constexpr double kOpenVelocity = 50.0, kVelocityStiffener = 0.9, kMostVelocity = 200.0, kOpenStiffness = 200.0, kCloseStiffness = 300.0;
//@re D AppKit -[NSTableRowData _startSwipeConsumeAnimationFromPercentage:targetPercentage:velocity:]
constexpr double kCatchUpStiffness = 800.0;
// durationForEpsilon:'s of -_animateSwipeWithGestureAmount:velocity:stiffness:.
//@re D AppKit -[NSTableRowData _animateSwipeWithGestureAmount:velocity:stiffness:]
constexpr double kEpsilon = 0.001;
//@re D AppKit -[NSTableViewActionButton _popIn]
constexpr double kGrow = 0.167, kSettle = 0.55, kSmall = 0.3, kSmallPicture = 0.12, kLarge = 1.16;
// How long a destructive action takes over the row.
//@own: the 0.15 seconds of TableReorder26B131.md section 10.2
constexpr double kLeave = 0.15;

//@own: the default curve of an animation context, eased in and out
double Eased(double part) { return Runtime::TimingCubic::Through(0.42, 0.0, 0.58, 1.0).At(std::clamp(part, 0.0, 1.0)); }

} // namespace

//@re D QuartzCore CA::Render::SpringAnimation::State::eval
double SwipeSpring::At(double now) const {
    const double t = std::max(now - since, 0.0), rate = std::sqrt(stiffness);
    return from + (to - from) * (1.0 - std::exp(-rate * t) * (1.0 + (rate - velocity) * t));
}

//@own: whether it stays within the epsilon of its end
bool SwipeSpring::Over(double now) const {
    const double t = std::max(now - since, 0.0), rate = std::sqrt(stiffness);
    return t > 1.0 / rate && std::exp(-rate * t) * (1.0 + (rate + std::abs(velocity)) * t) < kEpsilon;
}

//@own: the row as it was laid out; a side whose buttons went closes at once
void SwipeModel::SetGeometry(double row, const SwipeSide& leading, const SwipeSide& trailing) {
    row_ = row, leadingSide_ = leading, trailingSide_ = trailing;
    if (Side().count == 0 || Side().width <= 0.0) at_ = consumed_ = 0.0, tracking_ = consuming_ = false, release_.reset(), catchUp_.reset(), leaves_.reset(), popped_.clear();
}

//@re D AppKit -[NSTableRowData _setSwipeConsumePercentageWithRowActionIsTouch:isDestructive:totalDistanceToTrack:visualPositionToShowConsumeAsPercentage:]
std::optional<double> SwipeModel::ConsumesAt() const {
    const SwipeSide& side = Side();
    if (!side.full || side.width <= 0.0) return std::nullopt;
    double to = (side.destructive ? kConsumeDestructive : kConsume) * row_;
    if (to - kPastButtons < side.width) to = std::max(side.width + kPastButtons, row_);
    return to / side.width;
}

//@re D AppKit -[NSTableRowData _trackSwipeFromEvent:]
bool SwipeModel::Begin(double points, double now) {
    if (leaves_) return false;
    if (at_ <= 0.0) {
        const SwipeSide& side = points > 0.0 ? leadingSide_ : trailingSide_;
        if (points == 0.0 || side.count == 0 || side.width <= 0.0) return false;
        leading_ = points > 0.0, popped_.clear();
    }
    release_.reset(), closes_ = false;
    tracking_ = true, start_ = at_, amount_ = 0.0, speed_ = 0.0, moved_ = now;
    Move(points, now);
    return true;
}

// The fingers' way is taken at 0.4 up to the buttons' width. Past it the rest of the fingers' way to the end is spread over what is left of the
// row's, and past the end, or with nothing to do there, the row follows at a quarter.
//@re D AppKit ___58-[NSTableRowData _trackSwipeWithScrollEvent:usingHandler:]_block_invoke
void SwipeModel::Move(double points, double now) {
    if (!tracking_) return;
    const double out = leading_ ? points : -points;
    if (const double passed = now - moved_; passed > 0.0) speed_ = speed_ == 0.0 ? out / passed : (speed_ + out / passed) * 0.5;
    moved_ = now, amount_ += out;
    const SwipeSide& side = Side();
    double at = kStiffness * amount_ / side.width + start_;
    if (at > 1.0) {
        if (const std::optional<double> end = ConsumesAt()) {
            const double way = std::max((side.destructive ? kToEndDestructive : kToEnd) - side.width, kLeastToEnd);
            at = (at - 1.0) * side.width / way * (*end - 1.0) + 1.0;
            if (!side.destructive && at > *end) at = *end + (at - *end) * kPastEnd;
        } else {
            at = (at - 1.0) * kPastEnd + 1.0;
        }
    }
    Place_(std::clamp(at, 0.0, std::max(row_ / side.width, ConsumesAt().value_or(0.0))), now);
}

// Past the point where a swipe does the first action its button takes the room of all, and gives it back before it.
//@re D AppKit -[NSTableRowData _setSwipeAmount:fromSwipe:]
void SwipeModel::Place_(double at, double now) {
    at_ = at, now_ = now;
    const std::optional<double> end = ConsumesAt();
    const bool consuming = end && at_ >= *end;
    if (consuming != consuming_ && tracking_) consuming_ = consuming, catchUp_ = SwipeSpring{consumed_, consuming ? 1.0 : 0.0, kCatchUpStiffness, 0.0, now};
    popped_.resize(Side().count);
    for (std::size_t i = 0; i < popped_.size(); ++i)
        if (const Place place = ButtonAt(i); !popped_[i] && place.x + place.width * 0.5 <= GroupShown()) popped_[i] = now;
}

//@re D AppKit ___39-[NSTableRowData _trackSwipeFromEvent:]_block_invoke
void SwipeModel::End(double now) {
    if (!tracking_) return;
    tracking_ = false, now_ = now;
    const SwipeSide side = Side();
    if (const std::optional<double> end = ConsumesAt(); end && at_ >= *end) {
        if (side.destructive) return static_cast<void>(leaves_ = Leaving{at_, now});
        Release(0.0, kCloseStiffness, 0.0, now);
        if (consumed) consumed(leading_);
        return;
    }
    // Fingers that rested before they left have no speed.
    constexpr double kRested = 0.1;
    const double speed = now - moved_ > kRested ? 0.0 : kStiffness * speed_;
    if (std::abs(speed) <= kOpenVelocity) return Release(at_ > 0.5 ? 1.0 : 0.0, kOpenStiffness, 0.0, now);
    const double to = speed > kOpenVelocity && at_ > 0.0 ? 1.0 : 0.0, way = to * side.width - at_ * side.width;
    double velocity = way == 0.0 ? 0.0 : std::min(std::abs(speed / way) * kVelocityStiffener, kMostVelocity);
    if (speed > 0.0 && at_ > 1.0) velocity = -velocity;
    Release(to, kOpenStiffness, velocity, now);
}

//@re D AppKit -[NSTableRowData _animateSwipeWithGestureAmount:velocity:stiffness:]
void SwipeModel::Release(double to, double stiffness, double velocity, double now) {
    if (at_ == to) return;
    release_ = SwipeSpring{at_, to, stiffness, velocity, now};
}

//@own: what moves by itself taken to a time
bool SwipeModel::Step(double now) {
    now_ = now;
    if (std::exchange(opens_, false) && !tracking_ && !leaves_ && at_ <= 0.0 && trailingSide_.count > 0 && trailingSide_.width > 0.0) leading_ = false, popped_.clear(), Release(1.0, kOpenStiffness, 0.0, now);
    if (std::exchange(closes_, false) && !tracking_ && !leaves_ && at_ > 0.0 && (!release_ || release_->to != 0.0)) Release(0.0, kCloseStiffness, 0.0, now);
    if (catchUp_) {
        consumed_ = std::clamp(catchUp_->At(now), 0.0, 1.0);
        if (catchUp_->Over(now)) consumed_ = catchUp_->to, catchUp_.reset();
    }
    if (release_) {
        const SwipeSpring spring = *release_;
        const bool over = spring.Over(now);
        if (over) release_.reset();
        Place_(over ? spring.to : std::max(spring.At(now), 0.0), now);
        if (over && spring.to == 0.0) consumed_ = 0.0, consuming_ = false, catchUp_.reset(), popped_.clear();
    }
    if (leaves_ && Side().width > 0.0) {
        const double part = std::clamp((now - leaves_->since) / kLeave, 0.0, 1.0), whole = row_ / Side().width;
        at_ = leaves_->from + (std::max(whole, leaves_->from) - leaves_->from) * Runtime::TimingCubic::Through(0.0, 0.0, 0.58, 1.0).At(part);
        if (part >= 1.0) {
            leaves_.reset(), closes_ = true;
            if (consumed) consumed(leading_);
        }
    }
    const bool popping = std::ranges::any_of(popped_, [&](const std::optional<double>& since) { return since && now - *since < kGrow + kSettle; });
    return release_ || catchUp_ || leaves_ || closes_ || popping;
}

//@own: the row's way in points
double SwipeModel::Offset() const { return (leading_ ? 1.0 : -1.0) * at_ * Side().width; }

//@re D AppKit -[NSTableViewActionButtonsGroupView setButtonWidthRatio:consumeButtonWidthRatio:consumingActionButton:]
double SwipeModel::GroupShown() const {
    const double shown = at_ * Side().width, all = Side().width;
    // With an action that takes the room the buttons go with the row.
    return shown <= all || ConsumesAt() ? shown : all + (shown - all) * kPastEnd;
}

// They share the group's width, the outermost first; the one a swipe to the end does takes what the others give.
//@re D AppKit ___56-[NSTableViewActionButtonsGroupView layoutActionButtons]_block_invoke
SwipeModel::Place SwipeModel::ButtonAt(std::size_t button) const {
    const double all = std::max(GroupShown(), Side().width), count = static_cast<double>(std::max<std::size_t>(Side().count, 1));
    const double other = all / count * (1.0 - consumed_), first = all - other * (count - 1.0);
    return button == 0 ? Place{0.0, first} : Place{first + other * static_cast<double>(button - 1), other};
}

//@re D AppKit -[NSTableViewActionButton _popIn]
SwipeModel::Pop SwipeModel::PopOf(std::size_t button) const {
    if (button >= popped_.size() || !popped_[button]) return {kSmall, kSmallPicture, 0.0};
    const double since = now_ - *popped_[button];
    if (since < kGrow) {
        const double part = Eased(since / kGrow);
        return {kSmall + (kLarge - kSmall) * part, kSmallPicture + (kLarge - kSmallPicture) * part, part};
    }
    const double part = Eased((since - kGrow) / kSettle), scale = kLarge + (1.0 - kLarge) * part;
    return {scale, scale, 1.0};
}

} // namespace Glassier::Components
