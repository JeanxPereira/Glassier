#pragma once

#include <optional>

// How a scroll that a finger began goes on along one axis, UIScrollView's (UIKitCore 24B156, Glassier-Evidence Notes/UIKit/ScrollViewTouch24B156.md): the
// speed falls by the same part each millisecond, and past an edge the content is pulled back while what is left of the speed runs out.
//
// Open seams: TouchFastScroll (flicks one after another go faster by a multiplier that is not read; here each is its own), TouchTarget (how
// UIKit reaches another place than the lift's own is not read: here the speed falls faster or slower, so that it ends there).
namespace Glassier::Components {

// UIScrollViewDecelerationRateNormal and Fast: the part of the speed that is left after a millisecond.
inline constexpr double kDecelerationNormal = 0.998, kDecelerationFast = 0.99;

// The speed of a finger, from its last two stretches of over 8 ms.
class TouchVelocity {
public:
    void Reset() { *this = {}; }
    // It went `delta` points, at `now` in seconds.
    void Add(double delta, double now);
    // Points a second; none of it left when the finger rested before `now`.
    double At(double now) const;

private:
    double waiting_ = 0.0;        // the way since the last sample
    std::optional<double> last_;
    std::optional<double> current_, previous_;
};

class TouchDeceleration {
public:
    // From a position with a speed in points a second, in a content whose offset goes from 0 to `maximum`; not elastic, it stops at an edge.
    TouchDeceleration(double position, double velocity, double maximum, bool elastic, double rate = kDecelerationNormal);

    // To the seconds since the lift.
    void Advance(double seconds);
    double Position() const { return position_; }
    double Velocity() const { return velocity_ * 1000.0; }
    bool Done() const;
    // Where it ends, held to the content.
    double Destination() const;
    void Reach(double destination);
    // To a page's start instead, on the spring of UIScrollView's paging in a scroll view so wide.
    void Page(double destination, double width);
    // The content above grew by so much.
    void Adjust(double delta, double maximum) {
        position_ += delta, maximum_ = maximum;
        if (page_) page_->to += delta;
    }

private:
    bool Outside() const;
    void Turn(double until);
    double position_, velocity_;   // points a millisecond
    double maximum_, rate_;
    bool elastic_;
    double at_ = 0.0;              // milliseconds since the lift
    struct Paging {
        double to = 0.0, pull = 0.0, friction = 0.0;
        bool done = false;
    };
    std::optional<Paging> page_;
};

} // namespace Glassier::Components
