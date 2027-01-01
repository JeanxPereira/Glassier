#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// SwiftUI's Picker(.menu) on macOS 27.2.1 (26B131): DesignLibrary's MacPopupButton (body 0x195ded27c), the title and the two arrows over
// PushButtonFill, and the menu NSPopUpButtonCell opens with the chosen item's title over the button's. Notes: DesignLibrary\PopUpButton.md.
//
// In a grouped Form the border waits for the pointer: until then the title stands alone and the arrows have a border of their own.
//
// A pull-down button (a Menu with a title) is the same with one arrow and a menu under it, 4 narrower at least than the button.
//
// Seams: PopUpMenuLocation (the menu's item title is put over the button's title; the visual provider's own rectangle is not read).
namespace Glassier::Components {

struct PopUpButtonDrawing {
    std::string title;
    Size label;            // the widest title
    Size shown;            // the title's own
    InteractionState interaction = InteractionState::Idle;
    ControlSize controlSize = ControlSize::Regular;
    BorderShape shape = BorderShape::RoundedRectangle;
    Appearance appearance = Appearance::Light;
    bool appearsActive = true;
    bool pullsDown = false;
    bool hidesIndicator = false;
    bool waits = false;      // its border shows only for the pointer and the open menu (in a grouped Form)
    bool bordered = true;    // whether that border shows now; the arrows' own does where it does not
    MenuItem icon = {};      // whose symbol or picture stands before the title, where it has one
    double iconSide = 0.0;
};

// What is typed over a focused button: after a second of quiet the first item whose title begins with it, whatever the case, is chosen
// without the menu.
struct PopUpSearch {
    std::string typed;               // empty: none under way
    std::optional<double> due = {};  // none until a frame's clock is known
};
//@re D AppKit -[NSPopUpButtonCell keyDown:inRect:ofView:]
inline constexpr double PopUpSearchDelay = 1.0;
// The first title that begins with `typed`, whatever the case; -1 for none.
int ItemWithPartialTitle(const std::vector<std::string>& titles, const std::string& typed);

struct PopUpButtonView {
    std::vector<std::string> titles;
    int selection = 0;
    std::function<void(int)> action;
    std::vector<MenuItem> icons = {};   // for each title, an item whose symbol or picture is its icon, in the button and in the menu
    std::function<void(int)> preview = {};   // told the title the menu's highlight is on, -1 when it is on none any more
    Runtime::State<bool> open = false, hovered = false;
    Runtime::State<std::shared_ptr<PopUpSearch>> search = std::make_shared<PopUpSearch>();
    Runtime::Element body();
};

struct MenuButtonView {
    std::string title;
    std::vector<MenuItem> items;
    bool hidesIndicator = false;   // a pop-up with no arrow (NSPopUpNoArrow) showing its own hidden item: MacPopupButton, indicator hidden
    Runtime::State<bool> open = false, hovered = false;
    Runtime::State<std::shared_ptr<PopUpSearch>> search = std::make_shared<PopUpSearch>();
    Runtime::Element body();
};

Runtime::Element MenuButton(std::string title, std::vector<MenuItem> items);
// A pop-up with no arrow whose label is its own hidden item (NSUsesItemFromMenu NO), its menu the items: the colour pickers' 25 x 24 buttons.
// The item's image (the `ellipsis` symbol) is not drawn: its size and place in the label are not read (seam EllipsisLabel); the menu opens
// under the button as a pull-down's does (the pop-up options' alignment is not read, seam EllipsisMenuPlace).
Runtime::Element ArrowlessPopUp(std::vector<MenuItem> items);

// SwiftUI's Menu(content:label:): what lies over a view and opens a menu under it as a pull-down button does, `open` while it is. The label is the
// view's to draw.
Runtime::Element MenuArea(std::function<std::vector<MenuItem>()> items, Runtime::State<bool> open, std::function<void(bool)> hovered = {});

// An empty title is a Divider between two of the menu's sections: it has a number as the others do, and is never chosen. `preview` is told the title
// the open menu's highlight is on, and -1 when it leaves it: what would be chosen may be shown before it is.
Runtime::Element PopUpButton(std::vector<std::string> titles, int selection, std::function<void(int)> action = {}, std::function<void(int)> preview = {});
//@own: the binding's value and its write
inline Runtime::Element PopUpButton(std::vector<std::string> titles, Runtime::Binding<int> selection) {
    return PopUpButton(std::move(titles), *selection, selection.Setter());
}

inline constexpr const char* PopUpButtonKind = "PopUpButton";

void AppendPopUpButtons(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
