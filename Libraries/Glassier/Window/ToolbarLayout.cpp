#include <Glassier/Window/ToolbarLayout.h>

#include <algorithm>
#include <limits>
#include <numeric>

namespace Glassier::Window {

//@re D AppKit defaultUnifiedMetrics
std::array<double, 26> UnifiedToolbarMetrics() {
    return {4, 4, 0, 0, 0, 52, 66, 52, 52, 30, 22, 16, 8, 8, 8, 8, 14, 10, 4, 0, 16, 8, 3, 4, 4, 8};
}

namespace {

// _NSToolbarConfigurePlattersOnItems (0x18af24b5c): 1 and 3 make a platter of their own; 2 joins the open platter while the
// previous glass item's isNavigational matches, else opens one that stays open. An item without glass (0) is in no platter and
// leaves the open one as it is (the function's handling of it beyond "no glass" is not read).
//@re D AppKit _NSToolbarConfigurePlattersOnItems
std::vector<std::optional<int>> GroupPlatters(const std::vector<ToolbarItemSpec>& items) {
    std::vector<std::optional<int>> platter(items.size());
    int count = 0;
    std::optional<int> open;
    std::optional<bool> openNavigational;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const ToolbarItemSpec& item = items[i];
        // The items at one side of a separator are not beside those at the other.
        if (item.kind == ToolbarItemSpec::Kind::SidebarTracking || item.kind == ToolbarItemSpec::Kind::Tracking) open.reset(), openNavigational.reset();
        if (item.glassBehavior == 0) continue;
        if (item.glassBehavior == 1 || item.glassBehavior == 3) {
            platter[i] = count++;
            open.reset(), openNavigational.reset();
            continue;
        }
        if (!open || openNavigational != item.navigational) open = count++;
        openNavigational = item.navigational;
        platter[i] = *open;
    }
    return platter;
}

struct ItemWidth {
    double leading = 0.0, trailing = 0.0, whole = 0.0;
};
// An icon item's lateral insets, by its place in its group, and its width with them.
//@re D AppKit -[NSToolbarItemViewer _layoutSizeForIconViewSize:]
ItemWidth WidthOf(const std::vector<ToolbarItemSpec>& items, const std::vector<std::optional<int>>& platter, std::size_t i) {
    const std::array<double, 26> m = UnifiedToolbarMetrics();
    const bool first = !platter[i] || i == 0 || platter[i - 1] != platter[i];
    const bool last = !platter[i] || i + 1 == items.size() || platter[i + 1] != platter[i];
    const double leading = first ? m[18] : m[19], trailing = last ? m[18] : m[19];
    return {leading, trailing, std::max(items[i].iconWidth, 36.0) + leading + trailing};
}

//@own: whether an item divides the toolbar
bool Separates(const ToolbarItemSpec& item) { return item.kind == ToolbarItemSpec::Kind::SidebarTracking || item.kind == ToolbarItemSpec::Kind::Tracking; }

// A separator is one point wide and has metrics[0] at each side, whatever its group.
//@re D AppKit -[NSToolbarItemViewer _leadingLateralInsetIcon]
double SeparatorWidth() { return UnifiedToolbarMetrics()[0] * 2.0 + 1.0; }

// Where a separator ends: its line is on the divider's point, and its trailing inset follows.
//@re D AppKit -[NSToolbarItemViewer _updatePreferredTrailingPosition]
double SeparatorPosition(const ToolbarLayoutInput& input, std::size_t i) {
    const double divider = input.items[i].kind == ToolbarItemSpec::Kind::Tracking ? input.items[i].divider : input.sidebarDividerPosition;
    return std::max(divider, 0.0) + UnifiedToolbarMetrics()[0] + 1.0;
}

constexpr double kTitleMinimum = 160.0;      // minimumInlineWindowTitleWidth
constexpr double kTitleCompressed = 8.0;
constexpr double kSpaceMinimum = 8.0;

} // namespace

// The items are added by their priority, the first of the toolbar first among equals, while their least widths fit; the first that does not is
// still added if it fits compressed, and nothing after it is, even what would fit. The title comes before all of them. The sidebar's part always
// keeps its first item (alwaysShowsFirstSidebarItem), and its spaces ask for nothing. A space is never in the menu; it stays, with what is left.
//@re D AppKit -[NSBarLayout _visibleItems:inRect:]
ToolbarOverflow OverflowOf(const ToolbarLayoutInput& input, double indicator) {
    const std::array<double, 26> m = UnifiedToolbarMetrics();
    const std::vector<std::optional<int>> platter = GroupPlatters(input.items);
    const std::size_t count = input.items.size();
    ToolbarOverflow overflow;
    overflow.clipped.resize(count, false);

    // A part from `begin` to `end`, `room` wide.
    const auto clip = [&](std::size_t begin, std::size_t end, double room, bool sidebar) {
        const auto least = [&](std::size_t i, bool compressed) {
            switch (input.items[i].kind) {
            case ToolbarItemSpec::Kind::Icon: return WidthOf(input.items, platter, i).whole;
            case ToolbarItemSpec::Kind::Title: return compressed ? kTitleCompressed : kTitleMinimum;
            case ToolbarItemSpec::Kind::FlexibleSpace: return sidebar ? 0.0 : kSpaceMinimum;
            case ToolbarItemSpec::Kind::SidebarTracking:
            case ToolbarItemSpec::Kind::Tracking: return SeparatorWidth();
            }
            return 0.0;
        };
        const auto priority = [&](std::size_t i) { return input.items[i].kind == ToolbarItemSpec::Kind::Title ? std::numeric_limits<int>::max() : input.items[i].priority; };
        std::vector<std::size_t> order(end - begin);
        std::iota(order.begin(), order.end(), begin);
        std::ranges::stable_sort(order, std::ranges::greater{}, priority);
        // The first that is left out, of those in a room.
        const auto stop = [&](double wide) {
            double sum = 0.0;
            for (std::size_t k = 0; k < order.size(); ++k) {
                if (sum + least(order[k], false) <= wide) {
                    sum += least(order[k], false);
                    continue;
                }
                return sum + least(order[k], true) <= wide ? k + 1 : k;
            }
            return order.size();
        };
        std::size_t kept = stop(room);
        if (kept == order.size()) return;
        kept = stop(room - indicator);
        bool any = false, first = sidebar;
        for (std::size_t k = 0; k < order.size(); ++k) {
            if (input.items[order[k]].kind != ToolbarItemSpec::Kind::Icon) continue;
            if (k >= kept && !first) overflow.clipped[order[k]] = any = true;
            first = false;
        }
        if (any) overflow.indicators.push_back(end);
    };

    double x = m[0] + input.leadingSpace;
    std::size_t begin = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (!Separates(input.items[i])) continue;
        // A pane that is away has no part of its own: its items are with the next one's.
        const double end = SeparatorPosition(input, i);
        if (end - SeparatorWidth() <= x) continue;
        clip(begin, i, end - x - SeparatorWidth(), input.items[i].kind == ToolbarItemSpec::Kind::SidebarTracking);
        x = end, begin = i + 1;
    }
    clip(begin, count, input.width - m[1] - x, false);
    return overflow;
}

// NSToolbarView's _layoutItems:withAttributes:supportsGlass: (0x18ad0cb04) for display mode 2 (icon only):
// - an icon item is its icon plus its lateral insets, at least insets + 36 under Solarium (_layoutSizeForIconViewSize:
//   0x18acee41c); the leading inset is metrics[18] for the first item of a glass group and metrics[19] otherwise, the trailing one
//   likewise for the last (_leadingLateralInsetIcon 0x18acee678, _trailingLateralInsetIcon); an item without glass is taken as a
//   group of its own;
// - items abut (no spacing between them was found in _layoutItems or the viewer); the first starts at the leading toolbar inset,
//   metrics[0] and what the window's buttons take (_leadingToolbarInset 0x18ad0ca54, _toolbarLeadingSpace 0x18a43d998);
// - a tracking separator is one point (minSize 0x18a73fa98) between two insets of metrics[0], its point on the divider's
//   (_updatePreferredTrailingPosition 0x18a4e0608); with its pane collapsed, or too narrow for the items before it, after those
//   (-[NSBarLayout _updateAttributesOfItems:inRect:] 0x18aa35d9c: a part is never narrower than its items);
// - the title (NSToolbarTitleView) pads its text by metrics[21] when a navigational item is in the toolbar, else metrics[20], and by
//   metrics[18] after it (configureForLayoutInDisplayMode: 0x18adb4cc4, setAdjacentToNavigationItem: in
//   _assembleLayoutViewsIfNecessary 0x18ad0a258); its width is a quarter of the window's (0x18adb8478), at least 160 (0x18adb8438)
//   and at least 8 compressed (0x18adb842c), within what the toolbar has left;
// - a flexible space after the separator takes what the items after it leave up to the trailing toolbar inset, metrics[1]
//   (_trailingToolbarInset 0x18ad0dc2c); what several would share is not read: the first has it all;
// - a platter spans its items' glass rectangles (their icon parts) at metrics[12] from the top, _heightOfGlass high: the toolbar's
//   height less metrics[12] and metrics[13] (_layoutPlatter:withAttributes: 0x18a84493c).
//@re D AppKit -[NSToolbarView _layoutItems:withAttributes:supportsGlass:]
ToolbarLayout LayoutToolbar(const ToolbarLayoutInput& input) {
    const std::array<double, 26> m = UnifiedToolbarMetrics();
    const std::vector<std::optional<int>> platter = GroupPlatters(input.items);
    const double glassY = m[12], glassHeight = input.height - m[12] - m[13];
    const bool navigation = std::any_of(input.items.begin(), input.items.end(), [](const ToolbarItemSpec& item) { return item.navigational; });

    const auto width = [&](std::size_t i, double* lead, double* trail) {
        const ItemWidth of = WidthOf(input.items, platter, i);
        *lead = of.leading, *trail = of.trailing;
        return of.whole;
    };

    // The next separator after an item, and where it stands; without one the count.
    const auto separator = [&](std::size_t i) {
        while (++i < input.items.size() && !Separates(input.items[i])) {}
        return i;
    };
    const auto position = [&](std::size_t i) { return SeparatorPosition(input, i); };

    ToolbarLayout layout;
    layout.items.resize(input.items.size());
    double x = m[0] + input.leadingSpace;
    for (std::size_t i = 0; i < input.items.size(); ++i) {
        const ToolbarItemSpec& item = input.items[i];
        ToolbarPlacedItem& placed = layout.items[i];
        placed.platter = platter[i];
        switch (item.kind) {
        case ToolbarItemSpec::Kind::FlexibleSpace: {
            double after = 0.0, lead = 0.0, trail = 0.0;
            const std::size_t next = separator(i);
            for (std::size_t j = i + 1; j < next; ++j)
                if (input.items[j].kind == ToolbarItemSpec::Kind::Icon) after += width(j, &lead, &trail);
            const double end = next < input.items.size() ? position(next) - SeparatorWidth() : input.width - m[1];
            const double room = std::max(end - x - after, 0.0);
            placed.frame = placed.content = {x, 0.0, room, input.height};
            x += room;
            break;
        }
        case ToolbarItemSpec::Kind::SidebarTracking:
        case ToolbarItemSpec::Kind::Tracking: {
            const double end = std::max(x + SeparatorWidth(), position(i));
            placed.frame = {end - SeparatorWidth(), 0.0, SeparatorWidth(), input.height};
            placed.content = {end - m[0] - 1.0, 0.0, 1.0, input.height};
            x = end;
            break;
        }
        case ToolbarItemSpec::Kind::Icon: {
            double lead = 0.0, trail = 0.0;
            const double w = width(i, &lead, &trail);
            placed.frame = {x, 0.0, w, input.height};
            placed.content = {x + lead, glassY, w - lead - trail, glassHeight};
            x += w;
            break;
        }
        case ToolbarItemSpec::Kind::Title: {
            // In what is left before the next separator, or of the toolbar.
            double after = 0.0;
            const std::size_t next = separator(i);
            for (std::size_t j = i + 1; j < next; ++j) {
                double lead = 0.0, trail = 0.0;
                if (input.items[j].kind == ToolbarItemSpec::Kind::Icon) after += width(j, &lead, &trail);
                if (input.items[j].kind == ToolbarItemSpec::Kind::FlexibleSpace && next == input.items.size()) after += m[1];
            }
            const double room = std::max((next < input.items.size() ? position(next) - SeparatorWidth() : input.width) - x - after, 0.0);
            const double w = std::max(std::min(std::max(input.windowWidth * 0.25, kTitleMinimum), room), std::min(kTitleCompressed, room));
            const double lead = navigation ? m[21] : m[20], trail = m[18];
            placed.frame = {x, 0.0, w, input.height};
            placed.content = {x + lead, 0.0, std::max(w - lead - trail, 0.0), input.height};
            x += w;
            break;
        }
        }
    }

    for (std::size_t i = 0; i < layout.items.size(); ++i) {
        if (!platter[i]) continue;
        const auto index = static_cast<std::size_t>(*platter[i]);
        if (layout.platters.size() <= index) layout.platters.resize(index + 1);
        const Rect& glass = layout.items[i].content;
        Rect& p = layout.platters[index];
        if (p.width <= 0.0) {
            p = glass;
        } else {
            const double right = std::max(p.x + p.width, glass.x + glass.width);
            p.x = std::min(p.x, glass.x);
            p.width = right - p.x;
        }
        p.y = glassY, p.height = glassHeight;
    }
    return layout;
}

} // namespace Glassier::Window
