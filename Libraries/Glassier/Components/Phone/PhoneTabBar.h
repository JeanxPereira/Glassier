#pragma once

// The iPhone's tab bar (Notes: UIKit\TabBar24B156.md): a capsule of glass with the tabs in it, one of them on a pill that a finger drags as a lens.
//
// Seams: TabBarMorph (the bar goes to the circle and back on one spring: what UIKit does between is not read), TabAccessoryGlass (the accessory's glass is
// the regular one in a capsule), TabAccessoryInline (its right edge beside a small bar is the bar's own), TabSearch (a search tab in its own circle is not
// made), TabTitleKern (a title too long for its tab is not squeezed), TabBarContent (the symbols and titles do not take the glass's adapted colours),
// TabBarPocket (the soft edge what scrolls under the bar has is not read: it goes under the glass as it is), TabBarIdle (a long press or a drag does not open a small bar: a tap does).
#include "Components/Phone/PhoneControl.h"

#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/TabView.h>

#include <span>

namespace Glassier::Components {

inline constexpr double TabBarHeight = 62.0, TabBarMargin = 21.0, TabBarCircle = 48.0, TabBarCircleInset = 7.0;

// Where the bar's capsule is across a width, and the frame of each tab in it, which the pill takes too.
struct TabBarPlaces {
    Rect platter;
    std::vector<Rect> tabs;
};
// `natural`: what each tab's symbol and title take across.
TabBarPlaces TabBarLayout(std::span<const double> natural, double width, bool accessory);

// How far the bar has gone to the circle, by a scroll view's drags.
class TabBarScrollAway {
public:
    // Whether it is a scroll up that makes the bar small.
    void SetUp(bool up) { up_ = up; }
    // Whether it is the circle now; none where nothing was decided.
    std::optional<bool> Tell(const Runtime::ScrollGeometry& geometry, Runtime::ScrollMotion motion);
    void Open() { progress_ = 0.0, active_ = false; }
    double Progress() const { return progress_; }

private:
    bool up_ = false, active_ = false;
    double progress_ = 0.0;
    std::optional<double> last_;
};

// The bar under a finger: the pill goes with it, and its tab is chosen as it lifts.
class TabBarModel {
public:
    void Down(Point at, const TabBarPlaces& places, int selected);
    void Move(Point at);
    // The tab to choose, -1 for none.
    int Up();
    void Cancel() { held_ = false; }
    bool Held() const { return held_; }
    int Shown(int selected) const { return held_ && at_ >= 0 ? at_ : selected; }
    // The pill's middle under the finger.
    double Center() const;

    struct Motion {
        bool started = false;
        Runtime::AnimatedValue center{0.0}, width{0.0}, lift{0.0}, small{0.0};
        PhoneClock clock;
    } motion;

private:
    int TabAt(double x) const;
    TabBarPlaces places_;
    bool held_ = false;
    int at_ = -1;
    Point from_, x_;
    double grip_ = 0.0;   // where in the tab the finger took it
};

Runtime::Element PhoneTabView(std::vector<Tab> tabs, Runtime::Binding<int> selection, TabViewOptions options);

} // namespace Glassier::Components
