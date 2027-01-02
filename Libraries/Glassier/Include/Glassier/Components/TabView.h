#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Glassier::Asset {
class Catalog;
}

// NSTabView of macOS 27.2.1 (26B131) under Solarium, its tabs on top (initWithFrame:'s tabViewType and tabPosition): a segmented control in
// the navigation morphology centred over a TabPane box, the box's border cut behind it. The rules below are the view's geometry and its
// keyboard; the other three positions are read (Notes\AppKit\DisclosureTabs26B131.md 7 and 12.8) and not ported.
namespace Glassier::Components {

// The band the tabs take above the content: _tabHeight (24, 20 small, 15 mini, whatever the header) + kThemeContentRectTabBarInset[0] (8,
// 6 small, 4 mini) + 1 (-1 small, 0 mini): 33, 25, 19.
double TabStripHeight(ControlSize controlSize);

// contentRect (_themeContentRect, the view flipped, y down): inset 10 at the sides and 13 at the bottom, the strip at the top (7 without
// tabs).
Rect TabContentRect(const Rect& bounds, ControlSize controlSize, bool hasTabs);

// The bezel layer's frame (_bezelLayerFrame): _frameForBezelBorder (x + 4, y + d, w - 8, h - d - 6 with d 14, 10 small, 8 mini; the bounds
// without tabs) through _hackFrameToMatchLegacyBezelRect: (x + 3, y + 2 flipped, w - 6, h - 6). The draw path's 7 point widening near the
// window's edge is not the layer path's.
Rect TabBezelFrame(const Rect& bounds, ControlSize controlSize, bool hasTabs);

// The header's frame (_tabViewButtonFrame): the control's fitting size, its width held to the strip (bounds inset 11 at each side), centred
// in the strip above the content and edge-aligned to the backing pixels (`scale` pixels a point).
Rect TabHeaderFrame(const Rect& bounds, const Rect& content, Size header, double scale);

// The next tab a move of `delta` (+1 right, -1 left) gives from `from` (_findPreviousNextTab:loop:invertForR2L:startingAtTabItem:): the
// delta negated right to left, wrapping, the first item `selectable` allows (_shouldSelectTabViewItem:, the item enabled and the delegate
// agreeing); none with fewer than two items or no such item.
std::optional<int> TabStep(int from, int delta, int count, bool rightToLeft, const std::function<bool(int)>& selectable = {});

// A selection made from the keyboard waits 0.5 s on the focused item (_keyboardNavigateToTabAtIndex:), unless the enhanced user interface
// is on; a new move restarts it.
//@re D AppKit -[NSTabView _keyboardNavigateToTabAtIndex:]
inline constexpr double TabKeyboardSelectDelay = 0.5;
struct TabKeyboard {
    int focused = -1;
    std::optional<double> due;
};
void TabKeyboardFocus(TabKeyboard& keyboard, int index, double now, bool enhancedUserInterface = false);
// The item to select when the delay has run out by `now` (_keyboardNavigateDoSelectOfFocusItem:, only if it is not the selected one).
std::optional<int> TabKeyboardDue(TabKeyboard& keyboard, int selected, double now);

// The TabPane (CoreUI's kCUIWidgetTabPane: Aqua.car and DarkAqua.car element 21 part 22, presentation state 0, the 1 the same frame) at 1x
// and 2x, and the cell its nine-slice stretches: 1x columns 4, 8, 4 by rows 4, 1, 4 of 16 x 9, 2x 8, 8, 8 by 8, 2, 8 of 24 x 18.
struct TabPaneArt {
    std::shared_ptr<const Image> light[2], dark[2];   // [0] 1x, [1] 2x
};
std::shared_ptr<const TabPaneArt> LoadTabPaneArt(const Asset::Catalog& aqua, const Asset::Catalog& darkAqua, std::string* error);
Rect TabPaneCenter(double scale);

struct TabPaneDrawing {
    ControlSize controlSize = ControlSize::Regular;
    BorderShape shape = BorderShape::RoundedRectangle;
    Appearance appearance = Appearance::Light;
    std::shared_ptr<const TabPaneArt> art;
    std::optional<Rect> header;   // the header's frame in the view, and its background's radius
    double headerRadius = 0.0;
    std::shared_ptr<std::vector<double>> segments = std::make_shared<std::vector<double>>();   // the header's segment widths
};
inline constexpr const char* TabPaneKind = "TabPane";

// A tab view: the box at its bezel frame, `content` at contentRect, the titles as a navigation segmented control at the header frame. A
// pick goes to `action` at once from the pointer and after TabKeyboardSelectDelay from the arrows.
Runtime::Element TabView(std::vector<std::string> titles, int selected, std::function<void(int)> action, Runtime::Element content);
//@own: the binding's value and its write
inline Runtime::Element TabView(std::vector<std::string> titles, Runtime::Binding<int> selection, Runtime::Element content) {
    return TabView(std::move(titles), *selection, selection.Setter(), std::move(content));
}

// A page of a tab view, by its name, its symbol and a count at the symbol's corner (Tab(_:systemImage:value:), badge(_:)).
struct Tab {
    std::string title;
    std::string symbol = {};
    Runtime::Element content;
    std::string badge = {};
};

// TabBarMinimizeBehavior: whether an iPhone's bar becomes a small circle as what is over it scrolls.
enum class TabBarMinimizeBehavior : std::uint8_t { Automatic, OnScrollDown, OnScrollUp, Never };

struct TabViewOptions {
    TabBarMinimizeBehavior minimize = TabBarMinimizeBehavior::Automatic;
    std::optional<Runtime::Element> accessory = {};   // tabViewBottomAccessory(content:): over the bar, and beside it once it is small
};

// TabView(selection:content:): on an iPhone (InterfaceIdiomKey) a bar of glass over the foot of the page, which scrolls under it (Notes:
// UIKit\TabBar24B156.md); on a Mac the box of tabs above, without the symbols. A page is made when its tab is first chosen and keeps its state.
Runtime::Element TabView(std::vector<Tab> tabs, Runtime::Binding<int> selection, TabViewOptions options = {});

// The box's nine-slice picture, the header's background shape cut from it (the NSTabViewBezel-mask, destOut).
void AppendTabPanes(Runtime::DrawSpan list, Point origin, double scale, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
