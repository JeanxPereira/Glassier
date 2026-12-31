#pragma once

#include <Glassier/Types.h>

#include <array>
#include <optional>
#include <vector>

// NSToolbarView's layout of a unified toolbar under Solarium: which items share a glass platter, each item's width and lateral
// insets, the sidebar tracking separator, the platters and the inline title. Notes: Settings\SettingsWindow26B131.md sections 33,
// 36 and 38 (System Settings' toolbar read through AppKit).
namespace Glassier::Window {

// _NSToolbarMetricsGetDefault's table: defaultUnifiedMetrics (0x18b7bb1d0) under Solarium, indexed as AppKit reads it.
std::array<double, 26> UnifiedToolbarMetrics();

// An item of the toolbar, in the toolbar's order.
struct ToolbarItemSpec {
    enum class Kind {
        FlexibleSpace,     // what is left before the next separator goes here; with none after it, what is left of the toolbar
        SidebarTracking,   // NSTrackingSeparatorToolbarItem: a partition item aligned on the sidebar's divider
        Tracking,          // the same on another divider, `divider`
        Icon,              // an icon-only item (display mode 2)
        Title,             // NSToolbarTitleView: the window's title, inline
    };
    Kind kind = Kind::Icon;
    int glassBehavior = 0;      // 0 no glass, 1 a platter of its own, 2 joins the open platter, 3 its own with variant 13
    bool navigational = false;  // NSToolbarItem.isNavigational
    double iconWidth = 0.0;     // an icon item's icon view width; a WindowToolbar's item that leaves it 0 has a toolbar button's
    double divider = 0.0;       // where a Tracking's divider ends, in the toolbar
    int priority = 0;           // visibilityPriority: the higher stays longer in a narrow toolbar (low -1000, high 1000)
};

// What the layout is given: the toolbar's size, the sidebar divider's position in the toolbar's coordinates and the window's width.
struct ToolbarLayoutInput {
    double width = 0.0;              // the toolbar view's width
    double leadingSpace = 0.0;       // what the window's buttons take at its start (_toolbarLeadingSpace), when an item stands before the separator
    double height = 52.0;            // the toolbar view's height (metrics[5] for unified)
    double windowWidth = 0.0;        // the window frame's width (the title's preferred width)
    double sidebarDividerPosition = 0.0;   // sidebarDividerPosition: the sidebar pane's maxX
    std::vector<ToolbarItemSpec> items;
};

// One placed item: its frame in the toolbar, and for an icon item the icon part (the frame less its lateral insets); for the
// title the text's box (the frame less its paddings).
struct ToolbarPlacedItem {
    Rect frame;
    Rect content;
    std::optional<int> platter;      // the index of the platter the item is in
};

struct ToolbarLayout {
    std::vector<ToolbarPlacedItem> items;   // in the input's order
    std::vector<Rect> platters;             // each NSToolbarPlatterView's frame, a capsule (radius height / 2)
};

ToolbarLayout LayoutToolbar(const ToolbarLayoutInput& input);

// What a toolbar has no room for (NSBarLayout; Notes: AppKit\ToolbarOverflow26B131.md). Each part between the separators drops its own.
struct ToolbarOverflow {
    std::vector<bool> clipped;             // of the input's items
    std::vector<std::size_t> indicators;   // the clipped items' button stands before each of these; the items' count is the toolbar's end
};
// `indicator`: the width of that button with its insets.
ToolbarOverflow OverflowOf(const ToolbarLayoutInput& input, double indicator);

} // namespace Glassier::Window
