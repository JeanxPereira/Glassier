#pragma once

#include <array>
#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

// How a row follows two fingers and what it does when they leave, as NSTableRowData tracks a swipe on 26B131. No view and no window: lengths in
// points, times in seconds.
namespace Glassier::Components {

// The spring NSSpringAnimation has between two values: unit mass, damping 100, which Core Animation solves as critically damped.
struct SwipeSpring {
    double from = 0.0, to = 0.0, stiffness = 200.0, velocity = 0.0;   // the velocity in lengths of the way a second
    double since = 0.0;
    double At(double now) const;
    bool Over(double now) const;
};

// One edge's buttons: as wide as they ask together, and what a swipe to the end does.
struct SwipeSide {
    double width = 0.0;
    std::size_t count = 0;
    bool full = false, destructive = false;
};

class SwipeModel {
public:
    // The row's width without its ground's insets, and both sides. Asked again whenever the row is laid out.
    void SetGeometry(double row, const SwipeSide& leading, const SwipeSide& trailing);

    // Fingers down and their first move, positive to the right; false when the row has nothing on that side.
    bool Begin(double points, double now);
    void Move(double points, double now);
    void End(double now);
    // The trailing buttons shown without a finger, at the next step.
    void Open() { opens_ = true; }
    // Closed at the next step, on the spring of a press elsewhere.
    void Close() { closes_ = true; }
    // To `now`; true while something moves.
    bool Step(double now);

    // How far the row is from its place, positive to the right.
    double Offset() const;
    bool Leading() const { return leading_; }
    bool Shown() const { return at_ > 0.0; }
    bool Tracking() const { return tracking_; }
    bool Opening() const { return release_ && release_->to > 0.0; }
    // How much of the buttons shows, which past their width follows at a quarter.
    double GroupShown() const;
    // A button's place from the outer edge and its width.
    struct Place {
        double x = 0.0, width = 0.0;
    };
    Place ButtonAt(std::size_t button) const;
    // 0 to 1 as the first button takes the room of all.
    double Consumed() const { return consumed_; }
    // How far a button has come in: its own scale, its picture's and its opacity.
    struct Pop {
        double scale = 1.0, picture = 1.0, opacity = 1.0;
    };
    Pop PopOf(std::size_t button) const;

    // Where a swipe to the end begins, in widths of the buttons; none without one.
    std::optional<double> ConsumesAt() const;

    std::function<void(bool leading)> consumed;   // a swipe to the end was let go of

private:
    const SwipeSide& Side() const { return leading_ ? leadingSide_ : trailingSide_; }
    void Place_(double at, double now);
    void Release(double to, double stiffness, double velocity, double now);

    double row_ = 0.0;
    SwipeSide leadingSide_, trailingSide_;
    bool leading_ = false, tracking_ = false, closes_ = false, opens_ = false, consuming_ = false;
    double at_ = 0.0;       // in widths of the side's buttons
    double start_ = 0.0, amount_ = 0.0;
    double speed_ = 0.0, moved_ = 0.0;   // the fingers', in points a second, and when they moved last
    double consumed_ = 0.0;
    std::optional<SwipeSpring> release_, catchUp_;
    struct Leaving {
        double from = 0.0, since = 0.0;
    };
    std::optional<Leaving> leaves_;   // a destructive one on its way over the row
    std::vector<std::optional<double>> popped_;
    double now_ = 0.0;
};

} // namespace Glassier::Components
