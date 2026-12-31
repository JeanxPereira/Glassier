// Addresses are AppKit's but where SwiftUI is named.
#include <Glassier/Components/SplitView.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Glassier::Components {

namespace {

// The least width a divider is grabbed over (0x18a54b538).
constexpr double kGrab = 5.0;
// How near its width a grown window has to come: it is whole pixels.
constexpr double kGrown = 0.75;
// NSSplitViewItemFullscreenEdgeRevealDelay, seconds, NSSplitViewItemFullscreenEdgeInWindowPadding, and how far off the column the pointer still
// holds it (0x18a97600c).
constexpr double kEdgeDelay = 0.5, kEdgeInside = 4.0, kEdgeHold = 4.0;

//@own: the bounds of a column's width
double MinimumOf(const SplitColumn& c) { return c.minimum.value_or(0.0); }
//@own: the bounds of a column's width
double MaximumOf(const SplitColumn& c) { return c.maximum.value_or(std::numeric_limits<double>::infinity()); }

} // namespace

//@re D AppKit -[NSSplitViewItem setBehavior:]
SplitColumn SplitItem(SplitBehavior behavior) {
    SplitColumn c;
    c.behavior = behavior;
    switch (behavior) {
    case SplitBehavior::Plain: break;
    case SplitBehavior::Sidebar:
        c.minimum = 144.0, c.automaticMaximum = 250.0, c.preferredFraction = 0.15, c.holdingPriority = 260.0;
        c.canCollapse = c.collapsesWithWindow = c.revealsAtEdge = true;
        break;
    case SplitBehavior::ContentList: c.minimum = 200.0, c.automaticMaximum = 576.0, c.preferredFraction = 0.33, c.holdingPriority = 255.0; break;
    case SplitBehavior::Inspector: c.minimum = c.maximum = 270.0, c.holdingPriority = 261.0, c.canCollapse = true; break;
    }
    return c;
}

//@re D SwiftUI sub_19AD01E1C
SplitColumn NavigationColumn(SplitBehavior behavior) {
    SplitColumn c = SplitItem(behavior);
    if (behavior == SplitBehavior::Sidebar) c.minimum = 140.0;
    c.adjustsSafeArea = true;
    return c;
}

//@re D SwiftUI sub_19AD01EC8
SplitColumn NavigationColumn(SplitBehavior behavior, double width) {
    SplitColumn c = NavigationColumn(behavior);
    c.minimum = c.maximum = c.ideal = width;
    return c;
}

//@re D SwiftUI sub_19AD081F4
SplitColumn NavigationColumn(SplitBehavior behavior, std::optional<double> minimum, double ideal, std::optional<double> maximum) {
    SplitColumn c = NavigationColumn(behavior);
    if (minimum) c.minimum = minimum;
    c.maximum = maximum, c.ideal = ideal;
    if (maximum) c.automaticMaximum = maximum;
    return c;
}

//@own: the columns at their first widths
SplitViewModel::SplitViewModel(std::vector<SplitColumn> columns)
    : columns_(std::move(columns)), collapsed_(columns_.size(), false), byWindow_(columns_.size(), false), open_(columns_.size(), Runtime::AnimatedValue(1.0)) {
    for (const SplitColumn& c : columns_) preferred_.push_back(std::clamp(c.ideal.value_or(MinimumOf(c)), MinimumOf(c), MaximumOf(c)));
    widths_ = preferred_;
}

//@own: see the header
void SplitViewModel::SetColumns(std::vector<SplitColumn> columns) {
    if (columns.size() != columns_.size()) {
        const double width = std::exchange(width_, 0.0);
        *this = SplitViewModel(std::move(columns));
        width_ = width;
        Share();
        return;
    }
    if (columns == columns_) return;
    columns_ = std::move(columns);
    Share();
}

//@own: the least the open columns take together
double SplitViewModel::Least() const {
    double sum = 0.0;
    for (std::size_t i = 0; i < columns_.size(); ++i)
        if (!collapsed_[i]) sum += MinimumOf(columns_[i]);
    return sum + Lines();
}

//@own: see the header
std::optional<std::size_t> SplitViewModel::Find(SplitBehavior behavior) const {
    const auto found = std::ranges::find(columns_, behavior, &SplitColumn::behavior);
    return found == columns_.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - columns_.begin()));
}

// dividerStyle 2 is a point wide; the one beside a sidebar or an inspector, style 5, is over the column before it.
//@re D AppKit sub_18AB7BF9C
double SplitViewModel::Line(std::size_t divider) const {
    const auto glass = [&](std::size_t i) { return columns_[i].behavior == SplitBehavior::Sidebar || columns_[i].behavior == SplitBehavior::Inspector; };
    return divider + 1 >= columns_.size() || glass(divider) || glass(divider + 1) || collapsed_[divider] || collapsed_[divider + 1] ? 0.0 : SplitThinDividerWidth;
}

//@own: what the lines take of the window
double SplitViewModel::Lines() const {
    double sum = 0.0;
    for (std::size_t i = 0; i + 1 < columns_.size(); ++i) sum += Line(i);
    return sum;
}

// The size constraints (0x18a4acd54): each column its preferred width at its holding priority, so the lowest gives and takes first; equal
// ones share in proportion to their preferred widths, none over its automatic maximum or what it prefers (0x18a637eb4).
//@re D AppKit -[NSSplitView _updateSizeConstraints]
void SplitViewModel::Share() {
    std::vector<std::size_t> order;
    double rest = width_ - Lines();
    for (std::size_t i = 0; i < columns_.size(); ++i) {
        if (collapsed_[i]) continue;
        order.push_back(i), widths_[i] = preferred_[i], rest -= preferred_[i];
    }
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return columns_[a].holdingPriority < columns_[b].holdingPriority; });
    for (std::size_t at = 0; at < order.size() && rest != 0.0;) {
        std::size_t end = at;
        double total = rest;
        while (end < order.size() && columns_[order[end]].holdingPriority == columns_[order[at]].holdingPriority) total += preferred_[order[end++]];
        std::vector<std::size_t> group(order.begin() + static_cast<std::ptrdiff_t>(at), order.begin() + static_cast<std::ptrdiff_t>(end));
        rest = total;
        while (!group.empty()) {
            double sum = 0.0;
            for (const std::size_t i : group) sum += preferred_[i];
            // A column out of its bounds is held at them and the others share again.
            const auto share = [&](std::size_t i) { return sum > 0.0 ? preferred_[i] / sum * rest : rest / static_cast<double>(group.size()); };
            const auto held = std::find_if(group.begin(), group.end(), [&](std::size_t i) {
                const double most = end - at > 1 && columns_[i].automaticMaximum ? std::min(MaximumOf(columns_[i]), std::max(*columns_[i].automaticMaximum, preferred_[i])) : MaximumOf(columns_[i]);
                widths_[i] = std::clamp(share(i), MinimumOf(columns_[i]), most);
                return widths_[i] != share(i);
            });
            if (held == group.end()) {
                rest = 0.0;
                break;
            }
            rest -= widths_[*held];
            group.erase(held);
        }
        at = end;
    }
}

// The first column that goes with the window and no longer fits is collapsed (0x18ab75f48), and comes back when everything fits (0x18a5762c8).
//@re D AppKit sub_18A576B98
void SplitViewModel::SetWidth(double width) {
    if (width == width_) return;
    const bool first = width_ == 0.0;
    EndEdge();
    width_ = width;
    if (growing_) {
        // The column is as far open as the window has grown.
        const double room = growing_->to - growing_->from, grown = width_ - growing_->from;
        const double part = grown > room - kGrown ? 1.0 : std::clamp(grown / room, 0.0, 1.0);
        growing_->seconds = 0.0;
        open_[growing_->column].Jump(part);
        if (part < 1.0) return;
        growing_.reset();
    }
    for (std::size_t i = 0; i < columns_.size() && Least() > width_; ++i)
        if (columns_[i].collapsesWithWindow && !collapsed_[i]) SetCollapsed(i, true, !first), byWindow_[i] = true;
    for (std::size_t i = 0; i < columns_.size(); ++i)
        if (byWindow_[i] && collapsed_[i] && Least() + MinimumOf(columns_[i]) <= width_) SetCollapsed(i, false, true);
    Share();
}

//@own: a column's width now: its own by how far it is open; the plain column has what the others leave while one moves
double SplitViewModel::Shown(std::size_t column) const {
    std::size_t taker = columns_.size();
    double others = Lines();
    for (std::size_t i = 0; i < columns_.size(); ++i)
        if (!collapsed_[i] && open_[i].Settled() && (taker == columns_.size() || columns_[i].holdingPriority < columns_[taker].holdingPriority)) taker = i;
    if (column != taker || !std::any_of(open_.begin(), open_.end(), [](const Runtime::AnimatedValue& o) { return !o.Settled() || (o.Value() > 0.0 && o.Value() < 1.0); })) return widths_[column] * open_[column].Value();
    for (std::size_t i = 0; i < columns_.size(); ++i)
        if (i != taker) others += widths_[i] * open_[i].Value();
    return std::max(width_ - others, 0.0);
}

//@own: where a column begins
double SplitViewModel::Leading(std::size_t column) const {
    double x = 0.0;
    for (std::size_t i = 0; i < column; ++i) x += Shown(i) + Line(i);
    return x;
}

//@own: a column's place, mirrored from right to left
Rect SplitViewModel::Frame(std::size_t column, double height, Runtime::LayoutDirection direction) const {
    const double x = Leading(column), width = Shown(column);
    return {direction == Runtime::LayoutDirection::RightToLeft ? width_ - x - width : x, 0.0, width, height};
}

// The provider of _showBordersAwareDividerColor (0x18a82eb04).
//@re D AppKit sub_18A82EB04
Color SplitGlassDividerColor(Appearance appearance, bool increasedContrast, bool showBorders) {
    const bool dark = appearance == Appearance::Dark;
    const float white = dark ? 1.0f : 0.0f;
    const float alpha = increasedContrast ? (showBorders ? 0.65f : 0.2f) : showBorders ? 0.125f : dark ? 0.12f : 0.1f;
    return {white, white, white, alpha};
}

// The first column over the second and the last over the one before it, by the neighbour's automaticallyAdjustsSafeAreaInsets; with a leading
// one the last needs a column between them (_configureOverlays, 0x18ab75818). No width is asked.
//@re D AppKit -[NSSplitViewController _canOverlayItem:]
bool SplitViewModel::Overlaid(std::size_t column) const {
    const std::size_t count = columns_.size();
    if (count < 2 || (collapsed_[column] && open_[column].Settled())) return false;
    if (columns_[column].behavior == SplitBehavior::Sidebar) return column == 0 && columns_[1].adjustsSafeArea;
    if (columns_[column].behavior != SplitBehavior::Inspector || column + 1 != count) return false;
    return columns_[column - 1].adjustsSafeArea && count > (Overlaid(0) ? 2u : 1u);
}

//@re D AppKit -[NSSplitView _updateSafeAreaInsetsDuringUpdateConstraints:]
Runtime::EdgeInsets SplitViewModel::SafeArea(std::size_t column) const {
    Runtime::EdgeInsets insets;
    if (column == 1 && Overlaid(0)) insets.leading = Shown(0);
    if (column + 2 == columns_.size() && Overlaid(column + 1)) insets.trailing = Shown(column + 1);
    return insets;
}

//@re D AppKit ___38-[NSSplitView _updateStackConstraints]_block_invoke
Rect SplitViewModel::Extent(std::size_t column, double height, Runtime::LayoutDirection direction) const {
    const Runtime::EdgeInsets covered = SafeArea(column);
    const Rect frame = Frame(column, height, direction);
    const double left = direction == Runtime::LayoutDirection::RightToLeft ? covered.trailing : covered.leading;
    return {frame.x - left, 0.0, frame.width + covered.leading + covered.trailing, height};
}

// Its overhang is its width: stacked back over the edge of the column before it. shouldHideDividerAtIndex: with hidesFirstDivider and
// hidesLastDivider as they are made.
//@re D AppKit -[NSSplitViewController splitView:shouldHideDividerAtIndex:]
std::optional<Rect> SplitViewModel::GlassDivider(std::size_t divider, double height, Runtime::LayoutDirection direction) const {
    const auto gone = [&](std::size_t i) { return collapsed_[i] && open_[i].Settled(); };
    if (columns_[divider].behavior != SplitBehavior::Sidebar && columns_[divider + 1].behavior != SplitBehavior::Inspector) return std::nullopt;
    if ((divider == 0 && gone(0)) || (divider + 2 == columns_.size() && gone(divider + 1))) return std::nullopt;
    if (fullScreen_ && (columns_[divider].revealsAtEdge || columns_[divider + 1].revealsAtEdge)) return std::nullopt;
    const double x = Leading(divider + 1) - SplitGlassDividerWidth;
    return Rect{direction == Runtime::LayoutDirection::RightToLeft ? width_ - x - SplitGlassDividerWidth : x, 0.0, SplitGlassDividerWidth, height};
}

//@re D AppKit -[NSSplitView dividerThickness]
std::optional<Rect> SplitViewModel::ThinDivider(std::size_t divider, double height, Runtime::LayoutDirection direction) const {
    const double line = Line(divider), x = Leading(divider + 1) - line;
    if (line == 0.0) return std::nullopt;
    return Rect{direction == Runtime::LayoutDirection::RightToLeft ? width_ - x - line : x, 0.0, line, height};
}

// The wrapper holds its content at one width while the column's own runs (NSSplitViewWrapperView-ConstantBreadth): the first column's is held
// at its trailing edge, so it slides out by its leading one; the others' at their leading edge (0x18a9736ac).
//@re D AppKit sub_18AE9FF4C
Rect SplitViewModel::ContentFrame(std::size_t column, double height, Runtime::LayoutDirection direction) const {
    if (collapsed_[column] == false && open_[column].Settled()) return Frame(column, height, direction);
    const Rect frame = Frame(column, height, direction);
    const bool leads = column == 0, right = direction == Runtime::LayoutDirection::RightToLeft ? !leads : leads;
    return {right ? frame.x + frame.width - widths_[column] : frame.x, 0.0, widths_[column], height};
}

//@re D AppKit sub_18A54B538
std::optional<std::size_t> SplitViewModel::DividerAt(double x, double thickness) const {
    const double reach = std::max(thickness, kGrab);
    for (std::size_t i = 0; i + 1 < columns_.size(); ++i) {
        if (collapsed_[i] || collapsed_[i + 1]) continue;
        const double from = std::clamp(Leading(i + 1) - (Line(i) + reach) * 0.5, 0.0, std::max(width_ - reach, 0.0));
        if (x >= from && x < from + reach) return i;
    }
    return std::nullopt;
}

//@re D AppKit sub_18AB72A14
SplitViewModel::Limits SplitViewModel::LimitsOf(std::size_t divider) const {
    const SplitColumn &a = columns_[divider], &b = columns_[divider + 1];
    const double from = Leading(divider), to = from + (collapsed_[divider] ? 0.0 : widths_[divider]) + (collapsed_[divider + 1] ? 0.0 : widths_[divider + 1]);
    Limits l;
    l.minPossible = from, l.maxPossible = to;
    l.minAllowable = std::max(from + MinimumOf(a), to - MaximumOf(b));
    l.maxAllowable = std::max(l.minAllowable, std::min(to - MinimumOf(b), from + MaximumOf(a)));
    l.before = a.canCollapse, l.after = b.canCollapse;
    return l;
}

//@re D AppKit sub_18A54B9EC
SplitCursor SplitViewModel::CursorOf(std::size_t divider) const {
    const Limits l = LimitsOf(divider);
    const double x = Leading(divider + 1) - Line(divider);
    if (x <= l.minAllowable && !l.before) return SplitCursor::OnlyRight;
    if (x >= l.maxAllowable && !l.after) return SplitCursor::OnlyLeft;
    return SplitCursor::Both;
}

//@own: a press on the divider
void SplitViewModel::BeginDrag(std::size_t divider, double x) { drag_ = Drag{divider, x - Leading(divider + 1) + Line(divider)}; }

// Past the middle of what its least width leaves, a column that can collapses; else the divider is held between the two columns' bounds.
//@re D AppKit -[NSSplitView _resultOfDividerDragToLeadingPosition:withParams:]
void SplitViewModel::DragTo(double x) {
    if (!drag_) return;
    const std::size_t i = drag_->divider;
    const Limits l = LimitsOf(i);
    const double at = x - drag_->grab;
    const bool before = l.before && at < l.minPossible + (l.minAllowable - l.minPossible) * 0.5;
    const bool after = !before && l.after && at > l.maxPossible - (l.maxPossible - l.maxAllowable) * 0.5;
    const auto collapse = [&](std::size_t column, bool now) {
        if (collapsed_[column] != now) SetCollapsed(column, now, true);
        byWindow_[column] = false;
    };
    if (before || after) {
        collapse(before ? i : i + 1, true);
        return;
    }
    collapse(i, false), collapse(i + 1, false);
    const double held = std::clamp(at, l.minAllowable, l.maxAllowable);
    widths_[i] = held - l.minPossible, widths_[i + 1] = l.maxPossible - held;
    // A resize by the user is what every column prefers from then on.
    for (std::size_t c = 0; c < columns_.size(); ++c)
        if (!collapsed_[c]) preferred_[c] = widths_[c];
}

//@re D AppKit sub_18A9720F8
void SplitViewModel::DoubleClick(std::size_t divider) {
    for (const std::size_t i : {divider, divider + 1}) {
        if (!columns_[i].preferredFraction) continue;
        preferred_[i] = std::clamp(width_ * *columns_[i].preferredFraction, MinimumOf(columns_[i]), MaximumOf(columns_[i]));
        Share();
        return;
    }
}

//@re D AppKit -[NSSplitViewItem setCollapsed:]
void SplitViewModel::SetCollapsed(std::size_t column, bool collapsed, bool animated) {
    if (collapsed_[column] == collapsed) return;
    collapsed_[column] = collapsed, byWindow_[column] = false;
    growing_.reset(), edge_.reset();
    if (columns_[column].behavior == SplitBehavior::Sidebar) transient_ = false;
    open_[column].SetTarget(collapsed ? 0.0 : 1.0, Runtime::ValueAnimation::EaseInOut(animated ? SplitCollapseDuration : 0.0));
    Share();
}

//@re D AppKit -[NSSplitViewController toggleSidebar:]
std::optional<SplitGrowth> SplitViewModel::ToggleSidebar(const std::optional<SplitScreen>& screen, Runtime::LayoutDirection direction) {
    for (std::size_t i = 0; i < columns_.size(); ++i)
        if (columns_[i].behavior == SplitBehavior::Sidebar && columns_[i].canCollapse) return Toggle(i, screen, direction);
    return std::nullopt;
}

//@re D AppKit -[NSSplitViewController _setCollapsed:forSplitViewItem:animated:]
std::optional<SplitGrowth> SplitViewModel::Toggle(std::size_t column, const std::optional<SplitScreen>& screen, Runtime::LayoutDirection direction) {
    const std::optional<SplitGrowth> growth = screen && collapsed_[column] && open_[column].Settled() ? GrowthToShow(column, *screen, direction) : std::nullopt;
    const std::vector<double> widths = widths_;
    SetCollapsed(column, !collapsed_[column]);
    // The others keep the widths they have: the window makes the room.
    if (growth) widths_ = widths, open_[column].Jump(0.0), growing_ = Growing{column, width_, growth->width};
    return growth;
}

// _shouldGrowWindowToShowItem:withSize: (0x18a645158) for the default collapse behavior: the least the open columns take and this one's width are
// over the window's, and the screen has room at one side of it. A leading column grows the window at its leading edge where that is on the
// screen, else at the other; a trailing one the other way about.
//@re D AppKit -[NSSplitViewController _growingWindowAnchorEdgeToShowItem:withSize:atIndex:]
std::optional<SplitGrowth> SplitViewModel::GrowthToShow(std::size_t column, const SplitScreen& screen, Runtime::LayoutDirection direction) const {
    const double width = widths_[column];
    if (fullScreen_ || (-width <= screen.left && width_ + width >= screen.right) || width + Least() <= width_) return std::nullopt;
    const bool right = (column != 0) == (direction != Runtime::LayoutDirection::RightToLeft);   // the column is the window's right one
    // AppKit's window is never narrower than its columns' least; one that is comes to it here, or the column would go again at once.
    return SplitGrowth{std::max(width_ + width, width + Least()), right ? width_ + width > screen.right : -width >= screen.left};
}

//@own: the full-screen bit, and what the reveal held of it
void SplitViewModel::SetFullScreen(bool fullScreen) {
    if (fullScreen == fullScreen_) return;
    fullScreen_ = fullScreen;
    if (!fullScreen) EndEdge();
}

// The column out goes when the pointer is off it; one that is collapsed waits while the pointer is on the window's first points at its side.
//@re D AppKit ___68-[NSSplitViewController(RevealOnEdgeHover) _startObservingEdgeHover]_block_invoke.385
void SplitViewModel::PointAt(std::optional<double> x, Runtime::LayoutDirection direction) {
    if (!fullScreen_ || columns_.empty()) return;
    if (edge_ && !collapsed_[edge_->column]) {
        const Rect out = Frame(edge_->column, 0.0, direction);
        if (!x || *x < out.x - kEdgeHold || *x >= out.x + widths_[edge_->column] + kEdgeHold) EndEdge();
        return;
    }
    std::optional<std::size_t> at;
    if (x) {
        const bool right = direction == Runtime::LayoutDirection::RightToLeft;
        const bool left = *x >= 0.0 && *x <= kEdgeInside, end = *x >= width_ - kEdgeInside && *x <= width_;
        const auto reveals = [&](std::size_t i) { return columns_[i].revealsAtEdge && collapsed_[i] && (columns_[i].canCollapse || columns_[i].collapsesWithWindow); };
        if ((right ? end : left) && reveals(0)) at = 0;
        else if ((right ? left : end) && reveals(columns_.size() - 1)) at = columns_.size() - 1;
    }
    if (at == (edge_ ? std::optional(edge_->column) : std::nullopt)) return;
    edge_.reset();
    if (at) edge_ = Edge{*at, 0.0, byWindow_[*at]};
}

// A column that had gone with the window's size is again one of those (_autoCollapseArrangedView:animated:).
//@re D AppKit ___68-[NSSplitViewController(RevealOnEdgeHover) _startObservingEdgeHover]_block_invoke
void SplitViewModel::EndEdge() {
    if (!edge_) return;
    const Edge edge = *edge_;
    edge_.reset();
    if (collapsed_[edge.column]) return;
    SetCollapsed(edge.column, true);
    byWindow_[edge.column] = edge.byWindow;
}

//@re D AppKit sub_18AB7E11C
void SplitViewModel::Typed() {
    if (transient_) EndEdge();
}

//@own: the collapses and the rest at the edge on the host's clock; a window that does not come to the width asked for leaves the column whole
void SplitViewModel::Advance(double seconds) {
    if (edge_ && collapsed_[edge_->column] && (edge_->seconds += seconds) >= kEdgeDelay) {
        const Edge edge = *edge_;
        SetCollapsed(edge.column, false);
        edge_ = edge, transient_ = columns_[edge.column].behavior == SplitBehavior::Sidebar;
        return;
    }
    if (growing_ && (growing_->seconds += seconds) >= 2.0 * SplitCollapseDuration) {
        const std::size_t column = growing_->column;
        growing_.reset();
        open_[column].SetTarget(1.0, Runtime::ValueAnimation::EaseInOut(SplitCollapseDuration));
        Share();
    }
    for (Runtime::AnimatedValue& open : open_) open.Advance(seconds);
}

//@own: whether a collapse runs, or a rest at the edge is counted
bool SplitViewModel::Moving() const {
    return growing_ || (edge_ && collapsed_[edge_->column]) || std::any_of(open_.begin(), open_.end(), [](const Runtime::AnimatedValue& open) { return !open.Settled(); });
}

} // namespace Glassier::Components
