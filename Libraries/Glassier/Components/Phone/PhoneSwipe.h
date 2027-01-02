#pragma once

#include "../SwipeActions/SwipeModel.h"

#include <Glassier/Components/SwipeActions.h>
#include <Glassier/Runtime/Gesture.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

// What a finger across a row of an iPhone's list brings out: UISwipeActionDynamicPullView of iOS 26 (Notes: UIKit\List24B156.md).
//
// Seams: PhoneSwipeSprings (the buttons are where the row's own spring has them, and not each on a second one of 0.5 seconds), PhoneSwipeWheel (two
// fingers on a pad move the row as far as they go, where UIKit takes a share of its way for each kind of device), PhoneSwipeDelete (a row that is
// deleted goes over the side as the Mac's does), PhoneSwipeOtherEdge (a row stops at its place, where UIKit's gives a little the other way).
namespace Glassier::Components {

// SwipingRow for an iPhone. `inset`: how far the row is from the screen's side.
Runtime::Element PhoneSwipingRow(Runtime::Element row, std::string id, RowSwipes swipes, Runtime::Binding<std::string> open, double inset);

// What a button is made of in a row of a height.
struct PhoneSwipeLabel {
    enum class Kind { Symbol, Inline, Under } kind = Kind::Symbol;
    Size face{};           // the filled part
    double width = 0.0;    // the button's
    bool capsule = true;   // else a corner of 16
};
// What a button has to show: the title's size, and its picture's at the two sizes it is drawn in.
struct PhoneSwipeParts {
    bool pictured = false, titled = false;
    Size title{};
    double picture = 0.0;   // the picture's width beside a title
};
std::vector<PhoneSwipeLabel> PhoneSwipeLabels(const std::vector<PhoneSwipeParts>& buttons, double rowWidth, double rowHeight);

// How a row follows a finger and what it does when it leaves. Lengths in points, times in seconds.
class PhoneSwipeModel {
public:
    struct Side {
        std::vector<double> widths;
        bool full = false, destructive = false;
    };
    void SetGeometry(double row, double inset, Side leading, Side trailing);

    // The finger's first move, positive to the right; false when the row has nothing on that side. `x`: where it is over the row.
    bool Begin(double points, double x, double now);
    void Move(double points, double x, double now);
    void End(double now);
    void Open() { opens_ = true; }
    void Close() { closes_ = true; }
    bool Step(double now);

    double Offset() const { return leading_ ? at_ : -at_; }
    bool Leading() const { return leading_; }
    bool Shown() const { return at_ > 0.0; }
    bool Tracking() const { return tracking_; }
    bool Opening() const { return spring_ && spring_->to > 0.0; }
    bool Confirmed() const { return confirmed_; }

    // How far the buttons want the row, and where the first one is done as the finger leaves.
    double OpensAt() const;
    std::optional<double> ConfirmsAt() const;

    struct Button {
        double x = 0.0, width = 0.0;   // from the row's outer edge
        double scale = 1.0, opacity = 1.0;
        double slid = 0.0;             // 0 to 1 as its picture goes to the row's side
    };
    Button ButtonAt(std::size_t button) const;

    std::function<void(bool leading)> consumed;   // the first action is to be done

private:
    const Side& Now() const { return leading_ ? leadingSide_ : trailingSide_; }
    void GoTo(double to, double stiffness, double speed, double now);

    double row_ = 0.0, inset_ = 0.0;
    Side leadingSide_, trailingSide_;
    bool leading_ = false, tracking_ = false, confirmed_ = false, closes_ = false, opens_ = false;
    double at_ = 0.0;
    double way_ = 0.0, jump_ = 0.0;   // the finger's own way, and what is added to it as it confirms at the screen's side
    std::optional<SwipeSpring> spring_, past_, full_;
    double pastAt_ = 0.0, fullAt_ = 0.0;
    struct Leaving {
        double from = 0.0, since = 0.0;
    };
    std::optional<Leaving> leaves_;
    Runtime::VelocitySampler speed_;
    double total_ = 0.0, moved_ = 0.0;
};

} // namespace Glassier::Components
