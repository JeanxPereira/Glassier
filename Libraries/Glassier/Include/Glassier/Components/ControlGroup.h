#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// SwiftUI's ControlGroup outside a menu and a toolbar on macOS 27.2.1 (26B131), which is a segmented control whose segments act, each a button,
// a toggle or a menu; and NSComboButton, the same with a button's half and a menu's. Notes: SwiftUI\ControlGroup26B131.md,
// AppKit\ComboButton26B131.md, DesignLibrary\SegmentedControl.md.
//
// A segment with a menu and no action opens it at the press; one with both acts at a click and opens it when the press is held.
//
// Open seams: DropDownIndicator (NSDropDownIndicator's art is not read: a pull-down's chevron stands there), ComboBezel (NSSegmentItemView's own
// insets and heights are CoreUI's, not read: the segmented control's are taken), ControlGroupCorners (selected segments side by side keep their round
// corners), ControlGroupInMenu (in a menu and in a toolbar a group is something else, which is not made here), ControlGroupHold (the time of a
// hold is AppKit's own without the system's, and a drag past its slop of 6 does nothing of its own).
namespace Glassier::Components {

struct ControlGroupItem {
    std::string title = {};
    std::string symbol = {};   // before the title, or alone
    std::function<void()> action = {};
    std::optional<Runtime::Binding<bool>> on = {};   // a toggle, which a click turns over
    std::vector<MenuItem> menu = {};
    std::optional<bool> menuIndicator = {};   // by default shown when the menu has an action beside it
    bool enabled = true;
};

// What one segment draws.
struct ControlGroupSegment {
    std::string title, symbol;
    Size titleSize, symbolSize;
    double width = 0.0;
    double indicator = 0.0;   // the arrow's room, 0 without one
    bool enabled = true, on = false, toggles = false, menu = false;
};

struct ControlGroupDrawing {
    std::vector<ControlGroupSegment> segments;
    int pressed = -1;
    ControlSize controlSize = ControlSize::Regular;
    BorderShape shape = BorderShape::RoundedRectangle;
    MacSizeClass sizeClass = MacSizeClass::Medium;
    Appearance appearance = Appearance::Light;
    bool appearsActive = true;
};

// A press on a segment that has a menu and an action, until it is long enough.
struct ControlGroupHold {
    int segment = -1;
    std::optional<double> since;
};

struct ControlGroupView {
    std::vector<ControlGroupItem> items;
    bool combo = false;   // the last segment is a combo button's, as wide as its arrow
    Runtime::State<int> pressed = -1, open = -1, key = 0;
    Runtime::State<std::shared_ptr<ControlGroupHold>> hold = std::make_shared<ControlGroupHold>();
    Runtime::Element body();
};

// ControlGroup { ... }
Runtime::Element ControlGroup(std::vector<ControlGroupItem> items);

// NSComboButton's styles: the menu under an arrow of its own, or under the button when it is held.
enum class ComboButtonStyle : std::uint8_t { Split = 0, Unified = 1 };
Runtime::Element ComboButton(std::string title, std::function<void()> action, std::vector<MenuItem> menu, ComboButtonStyle style = ComboButtonStyle::Split);
Runtime::Element ComboButton(std::string title, std::string systemImage, std::function<void()> action, std::vector<MenuItem> menu,
                             ComboButtonStyle style = ComboButtonStyle::Split);

inline constexpr const char* ControlGroupKind = "ControlGroup";
inline constexpr double SegmentMenuDelay = 0.25;

void AppendControlGroups(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
