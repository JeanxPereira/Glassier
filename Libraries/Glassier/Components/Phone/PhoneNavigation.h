#pragma once

// A NavigationStack as an iPhone has it (Notes: UIKit\NavigationBar24B156.md): over each page a bar with the way back, its items on glass and its title,
// large under them until the page scrolls; the pages slide over each other, and a finger from left to right takes the top one away.
//
// Seams: NavigationBarContents (each page has a bar of its own, which goes with it: UIKit has one, whose contents change over), NavigationBarPocket (what
// scrolls under the bar goes into the page's own ground, not through the scroll view's edge effect), NavigationTitleVelocity (the small title comes and
// goes as after a slow scroll, by the spring of 0.45), NavigationSwipe (where UIKit begins a swipe back is not read: it may anywhere what does not go across
// by itself is, and it does not give past the page's width), NavigationPageCard (no rounded corners and no shadow on the page that slides),
// NavigationItemGap (8 between two platters and beside the title), NavigationBackTitle (the button never has the title of the page before).
#include "Components/Phone/PhoneControl.h"

#include <Glassier/Components/NavigationStack.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Runtime/Layout.h>

#include <array>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Glassier::Components {

inline constexpr double PhoneBarRow = 44.0, PhoneBarHeight = 54.0, PhoneLargeTitle = 52.0;

// navigationTitle(_:), toolbar(content:) and navigationBarTitleDisplayMode(_:) of the views below, the last one's.
struct TitleKey {
    using Value = std::string;
    //@own: no title
    static Value DefaultValue() { return {}; }
    //@own: the last that is one
    static void Reduce(Value& value, const Value& next) {
        if (!next.empty()) value = next;
    }
};
struct BarItemsKey {
    using Value = std::shared_ptr<const std::vector<WindowToolbarItem>>;
    //@own: no items
    static Value DefaultValue() { return nullptr; }
    //@own: the last that are any
    static void Reduce(Value& value, const Value& next) {
        if (next) value = next;
    }
};
struct TitleModeKey {
    using Value = TitleDisplayMode;
    //@own: as the page before
    static Value DefaultValue() { return TitleDisplayMode::Automatic; }
    //@own: the last that chooses
    static void Reduce(Value& value, const Value& next) {
        if (next != TitleDisplayMode::Automatic) value = next;
    }
};

// How much the large title is grown by a pull of `past` points beyond the top; `height` is the screen's, `room` over `width` what the title may take.
double LargeTitleScale(double past, double scale, double height, double width, double room);
// Where a lifted scroll that would end at `offset` ends, so that the large title shows whole or not at all.
double LargeTitleRest(double offset);

// A finger that takes the top page away: how far it is, and whether it goes on by itself once let go.
class BackSwipe {
public:
    void Begin(double now);
    void Move(double points, double width, double now);
    double Progress() const;
    bool Completes(double width) const;

private:
    // _updateStatistics:firstSample:finalSample: (185c697ac): the means of the last three samples, in parts of the width.
    std::array<double, 3> speeds_{}, gains_{};
    double points_ = 0.0, at_ = 0.0;              // the finger's way, and the part of the width it is
    double time_ = 0.0, asked_ = 0.0, place_ = 0.0;   // of the last sample taken, and of the last one offered
    double speed_ = 0.0, gain_ = 0.0, meanSpeed_ = 0.0, meanGain_ = 0.0;
    std::size_t count_ = 0;
};

// What a stack keeps of its pages' motion.
struct PhoneStackState {
    BackSwipe swipe;
    double width = 0.0;
    bool moving = false;             // the page under the top one shows
    std::optional<double> until;     // the host's time it is over
    std::function<void()> back;      // the top page away, on a spring
    std::map<std::string, TitleDisplayMode> modes;
};

// A stack's pages: `names` are their ids, the root first.
Runtime::Element PhonePages(std::shared_ptr<PhoneStackState> state, std::vector<Runtime::Element> pages, std::vector<std::string> names, Runtime::State<double> progress, Runtime::State<int> tick);

} // namespace Glassier::Components
