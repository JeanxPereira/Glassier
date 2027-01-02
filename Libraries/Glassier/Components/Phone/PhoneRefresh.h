#pragma once

#include <Glassier/Runtime/View.h>

#include <array>

// A scroll view pulled down to be brought up to date: UIRefreshControl of iOS 26 and what it shows (Notes: UIKit\List24B156.md).
//
// Seams: PhoneRefreshReturn (the 0.3 seconds the content takes back to its top are UIScrollView's usual ones, its own number is not read),
// PhoneRefreshPlace (past its own height the control's middle goes down by half of what the pull goes on by),
// PhoneRefreshImpact (a phone's tap as the pull is enough).
namespace Glassier::Components {

// How high the large title of the page is, which stands under what a pull shows.
struct PhoneTitleRoomKey {
    using Value = double;
    static Value DefaultValue() { return 0.0; }
};
// Whether something of a page is pulled to be brought up to date: the room is then that one's, and the title does not grow.
struct PhoneRefreshesKey {
    using Value = bool;
    static Value DefaultValue() { return false; }
    static void Reduce(Value& value, const Value& next) { value = value || next; }
};

inline constexpr double PhoneRefreshHeight = 60.0;

// What a pull has come to.
class PhoneRefreshModel {
public:
    enum class State { Idle, Revealing, Refreshing, Leaving, LeavingHeld };
    // How much of the room over the content shows, in a scroll view of a height; true once, where the pull is enough.
    bool Tell(double visible, bool held, double height);
    // It is up to date.
    void End(bool held);
    State Now() const { return state_; }
    double Visible() const { return visible_; }
    // 0 to 1, by the pull.
    double Revealed() const;
    // The pull that is enough, in a scroll view of a height.
    static double Enough(double height);

private:
    State state_ = State::Idle;
    double visible_ = 0.0, enough_ = PhoneRefreshHeight;
};

// One of the eight petals: how it is turned and grown, and its opacity.
struct PhoneRefreshLook {
    double turned = 0.0;   // all of them, in radians
    double scale = 1.0;    // of them all
    double seed = 1.0, out = 0.0;   // a petal's own growth, and how far it goes out
    std::array<double, 8> opacity{};
};
PhoneRefreshLook PhoneRefreshRevealing(double revealed);
// Since the pull was enough; and since it was let go, `before` seconds after that.
PhoneRefreshLook PhoneRefreshSpinning(double since, double stiffness);
PhoneRefreshLook PhoneRefreshLeaving(double since, double before, double stiffness);

} // namespace Glassier::Components
