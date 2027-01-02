#include <Glassier/Runtime/TouchDeceleration.h>

#include <algorithm>
#include <cmath>

namespace Glassier::Components {

namespace {

constexpr double kBounce = 0.01005;      // of the way outside, the part that goes each millisecond, as an exponent
constexpr double kOutside = 0.5;         // nearer to an edge than this, it is at it
constexpr double kStill = 0.0001;        // the square of a speed that is none
constexpr double kRested = 0.1;          // a finger this long without a move lifts with no speed (seam TouchRest: not read)

} // namespace

// The moves within 8 ms are one stretch.
//@re D UIKitCore -[UIPanGestureRecognizer _centroidMovedTo:atTime:affectingTranslation:]
void TouchVelocity::Add(double delta, double now) {
    constexpr double kShortest = 0.008;
    waiting_ += delta;
    if (!last_) {
        last_ = now, waiting_ = 0.0;
        return;
    }
    if (now - *last_ <= kShortest) return;
    previous_ = current_, current_ = waiting_ / (now - *last_);
    last_ = now, waiting_ = 0.0;
}

// The older stretch counts for more.
//@re D UIKitCore -[UIPanGestureRecognizer velocityInView:]
double TouchVelocity::At(double now) const {
    constexpr double kPrevious = 0.8;
    if (!current_ || now - *last_ > kRested) return 0.0;
    return previous_ ? *current_ * (1.0 - kPrevious) + *previous_ * kPrevious : *current_;
}

//@own: see the header
TouchDeceleration::TouchDeceleration(double position, double velocity, double maximum, bool elastic, double rate)
    : position_(position), velocity_(velocity / 1000.0), maximum_(maximum), rate_(rate), elastic_(elastic) {}

//@own: whether it is past an edge
bool TouchDeceleration::Outside() const { return position_ < 0.0 || position_ > maximum_; }

// The time on the way to an edge is that part of the step which the way to it is of the step's whole way.
//@re D UIKitCore -[UIScrollView _getBouncingDecelerationOffset:forTimeInterval:lastUpdateOffset:min:max:decelerationFactor:decelerationLnFactor:velocity:]
void TouchDeceleration::Advance(double seconds) {
    double left = seconds * 1000.0 - at_;
    if (left <= 0.0) return;
    if (page_) return Turn(at_ + left);
    at_ += left;
    const double ln = std::log(rate_), reach = rate_ / (1.0 - rate_);
    if (!Outside()) {
        const double fall = std::exp(ln * left), to = position_ + velocity_ * reach * (1.0 - fall);
        if (to >= 0.0 && to <= maximum_) {
            position_ = to, velocity_ *= fall;
            return;
        }
        const double edge = to < 0.0 ? 0.0 : maximum_, part = (edge - position_) / (to - position_);
        velocity_ *= std::exp(ln * left * part), left *= 1.0 - part, position_ = edge;
        if (!elastic_) {
            velocity_ = 0.0;
            return;
        }
    }
    const double edge = position_ < 0.0 || (position_ == 0.0 && velocity_ < 0.0) ? 0.0 : maximum_;
    const double back = std::exp(-kBounce * left), fall = std::exp(ln * left);
    position_ = edge + back * (position_ - edge) + back * velocity_ * reach * (1.0 - fall);
    velocity_ *= fall * back;
}

//@re D UIKitCore -[UIScrollView _smoothScrollSyncWithUpdateTime:]
bool TouchDeceleration::Done() const {
    if (page_) return page_->done;
    const double beyond = std::max(-position_, position_ - maximum_);
    return velocity_ * velocity_ < kStill && beyond < kOutside;
}

//@own: all the way the speed has in it
double TouchDeceleration::Destination() const { return page_ ? page_->to : std::clamp(position_ + velocity_ * rate_ / (1.0 - rate_), 0.0, std::max(maximum_, 0.0)); }

// The pull and what is left of the speed each millisecond go by the width, down as across.
//@re D UIKitCore -[UIScrollView setBounds:]
void TouchDeceleration::Page(double destination, double width) {
    const double wide = std::min(width, 1024.0);
    page_ = Paging{destination, 0.000359090909090909 - 0.000000184659090909091 * wide, 0.966818181818182 + 0.00000994318181818158 * wide, false};
}

// Done where it has come, or as it goes past the page with next to no speed.
//@re D UIKitCore -[UIScrollView _getPagingDecelerationOffset:forTimeInterval:]
void TouchDeceleration::Turn(double until) {
    Paging& page = *page_;
    for (; !page.done && at_ + 1.0 <= until; at_ += 1.0) {
        const double left = page.to - position_;
        velocity_ = (velocity_ + left * page.pull) * page.friction, position_ += velocity_;
        const bool past = left * (page.to - position_) < 0.0;
        page.done = (std::abs(velocity_) < 0.01 && std::abs(left) <= 1.0) || (past && std::abs(velocity_) < 0.1);
    }
    if (page.done) position_ = page.to, velocity_ = 0.0;
}

// The way is v r / (1 - r). A speed that does not go there is one that does.
//@own: see the seam TouchTarget
void TouchDeceleration::Reach(double destination) {
    const double way = destination - position_;
    if (std::abs(way) < 1.0e-6) velocity_ = 0.0;
    else if (velocity_ * way <= 0.0 || way / (velocity_ + way) < 0.9) rate_ = kDecelerationFast, velocity_ = way * (1.0 - rate_) / rate_;
    else rate_ = way / (velocity_ + way);
}

} // namespace Glassier::Components
