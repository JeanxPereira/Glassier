#pragma once

#include <Glassier/Runtime/AnimatedValue.h>
#include <Glassier/Runtime/Layout.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <optional>
#include <vector>

// The columns of a window: NSSplitViewController's items side by side, as NavigationSplitView makes them on the Mac (Notes\AppKit\
// SplitView26B131.md). The model has the widths: how a window's resize is shared, how a divider is dragged and where a column collapses. Its
// owner places each column's view in Frame and keeps the content at ContentFrame, which a collapse slides and does not lay out narrower.
//
// A sidebar or inspector lies over its neighbour at any width of the window when the neighbour adjusts its safe area (SplitViewOverlay26B131.md):
// the neighbour's view has the whole of Extent, and what the column covers is its safe area's inset. It looks as it does beside it; there is no
// floating form of its own in a window. The divider beside a glass column is a line over the edge before it, which takes no room; between two
// others it is a point of its own.
//
// A column shown again in a window too narrow for it and the others' least widths asks for a wider one (ToggleSidebar's answer): the owner sizes
// the window over SplitCollapseDuration and the column opens as the width comes, the others standing still. In full screen a collapsed sidebar
// comes out once the pointer has rested at its edge of the screen, and goes when the pointer leaves it or something is typed elsewhere.
//
// Open seams: SplitPreferredReset (the widths a window's resize left become the preferred ones 8 s after it), SplitTiledEdge (the reveal's own
// widths of the edge for a window that shares its full screen, and for a Dock at that side).
namespace Glassier::Components {

enum class SplitBehavior : std::uint8_t { Plain, Sidebar, ContentList, Inspector };

struct SplitColumn {
    SplitBehavior behavior = SplitBehavior::Plain;
    std::optional<double> minimum = {}, maximum = {}, automaticMaximum = {};
    std::optional<double> preferredFraction = {};   // of the whole, which a double click on the divider goes to
    double holdingPriority = 250.0;                 // the lowest takes a window's resize first
    bool canCollapse = false, collapsesWithWindow = false;
    bool revealsAtEdge = false;                     // revealsOnEdgeHoverInFullscreen
    std::optional<double> ideal = {};               // the first width; its minimum without one
    bool adjustsSafeArea = false;                   // it extends under a sidebar or inspector beside it (SwiftUI's columns do)
    bool operator==(const SplitColumn&) const = default;
};

// An item as NSSplitViewItem's factory makes it.
SplitColumn SplitItem(SplitBehavior behavior);
// NavigationSplitView's column: SwiftUI's own minimum for the behavior.
SplitColumn NavigationColumn(SplitBehavior behavior);
// navigationSplitViewColumnWidth(_:) and (min:ideal:max:).
SplitColumn NavigationColumn(SplitBehavior behavior, double width);
SplitColumn NavigationColumn(SplitBehavior behavior, std::optional<double> minimum, double ideal, std::optional<double> maximum);

// The line of a divider beside glass: its width in points, and its colour.
inline constexpr double SplitGlassDividerWidth = 0.5;
// NSSplitView's thin divider, between two columns that are no glass.
inline constexpr double SplitThinDividerWidth = 1.0;
Color SplitGlassDividerColor(Appearance appearance, bool increasedContrast = false, bool showBorders = false);

// Which way a divider can go from where it is, for the pointer over it.
enum class SplitCursor : std::uint8_t { Both, OnlyLeft, OnlyRight };

// How long a column takes to open or collapse, seconds.
inline constexpr double SplitCollapseDuration = 0.25;

// The room a window has: its screen's visible left and right edges in the window's own coordinates.
struct SplitScreen {
    double left = 0.0, right = 0.0;
};
// The width the window is to take, and the edge of it that stays where it is.
struct SplitGrowth {
    double width = 0.0;
    bool keepsRight = false;
    bool operator==(const SplitGrowth&) const = default;
};

class SplitViewModel {
public:
    explicit SplitViewModel(std::vector<SplitColumn> columns);

    std::size_t Count() const { return columns_.size(); }
    SplitBehavior Behavior(std::size_t column) const { return columns_[column].behavior; }
    bool CanCollapse(std::size_t column) const { return columns_[column].canCollapse; }
    // The first column of a behavior; none without one.
    std::optional<std::size_t> Find(SplitBehavior behavior) const;
    // The columns' bounds and priorities as they are now, the widths kept; another number of columns starts over.
    void SetColumns(std::vector<SplitColumn> columns);
    // The window's width: what it gained or lost goes to the columns by their holding priorities. A column that goes with the window's size
    // collapses while the rest does not fit, and comes back when it does.
    void SetWidth(double width);
    // The column's place now, a collapse running; and the content's in the same coordinates, at its own width.
    Rect Frame(std::size_t column, double height, Runtime::LayoutDirection direction = Runtime::LayoutDirection::LeftToRight) const;
    Rect ContentFrame(std::size_t column, double height, Runtime::LayoutDirection direction = Runtime::LayoutDirection::LeftToRight) const;

    // Whether the column lies over its neighbour; the column's whole place then, under the ones over it, and what they cover of it.
    bool Overlaid(std::size_t column) const;
    Rect Extent(std::size_t column, double height, Runtime::LayoutDirection direction = Runtime::LayoutDirection::LeftToRight) const;
    Runtime::EdgeInsets SafeArea(std::size_t column) const;
    // The line between two columns that are no glass; none beside a glass one.
    std::optional<Rect> ThinDivider(std::size_t divider, double height, Runtime::LayoutDirection direction = Runtime::LayoutDirection::LeftToRight) const;
    // The line of the glass divider after a column; none beside a collapsed first or last one.
    std::optional<Rect> GlassDivider(std::size_t divider, double height, Runtime::LayoutDirection direction = Runtime::LayoutDirection::LeftToRight) const;

    // The divider at an x (its number that of the column before it), drawn `thickness` wide and grabbed over 5 points at least.
    std::optional<std::size_t> DividerAt(double x, double thickness = 0.5) const;
    SplitCursor CursorOf(std::size_t divider) const;
    void BeginDrag(std::size_t divider, double x);
    void DragTo(double x);
    void EndDrag() { drag_.reset(); }
    bool Dragging() const { return drag_.has_value(); }
    void DoubleClick(std::size_t divider);

    bool Collapsed(std::size_t column) const { return collapsed_[column]; }
    void SetCollapsed(std::size_t column, bool collapsed, bool animated = true);
    // toggleSidebar: the first sidebar that can collapse. With the screen's room: the width the window is to grow to for it, when it has to.
    std::optional<SplitGrowth> ToggleSidebar(const std::optional<SplitScreen>& screen = std::nullopt, Runtime::LayoutDirection direction = Runtime::LayoutDirection::LeftToRight);
    // The same of any column that can collapse (setCollapsed: through its animator).
    std::optional<SplitGrowth> Toggle(std::size_t column, const std::optional<SplitScreen>& screen = std::nullopt, Runtime::LayoutDirection direction = Runtime::LayoutDirection::LeftToRight);
    // Whether the window grows to show a collapsed column, and how.
    std::optional<SplitGrowth> GrowthToShow(std::size_t column, const SplitScreen& screen, Runtime::LayoutDirection direction = Runtime::LayoutDirection::LeftToRight) const;

    // The window is in full screen: no divider beside a sidebar, and the reveal at the edge.
    void SetFullScreen(bool fullScreen);
    // The pointer in full screen; none when it is gone. Advance counts its rest at the edge.
    void PointAt(std::optional<double> x, Runtime::LayoutDirection direction = Runtime::LayoutDirection::LeftToRight);
    // The sidebar is out by the reveal alone.
    bool Transient() const { return transient_; }
    // A key typed with no Command or Control while the focus is not in the sidebar.
    void Typed();
    void Advance(double seconds);
    bool Moving() const;

private:
    struct Drag {
        std::size_t divider = 0;
        double grab = 0.0;   // the pointer's x less the divider's
    };
    struct Limits {
        double minPossible = 0.0, minAllowable = 0.0, maxAllowable = 0.0, maxPossible = 0.0;
        bool before = false, after = false;   // which neighbour collapses
    };
    // A column opening with the window's width.
    struct Growing {
        std::size_t column = 0;
        double from = 0.0, to = 0.0;   // the window's width as it began, and the one it was asked for
        double seconds = 0.0;          // since when its width has not changed
    };
    // The sidebar at the screen's edge: waiting there, then out.
    struct Edge {
        std::size_t column = 0;
        double seconds = 0.0;
        bool byWindow = false;   // it had gone with the window's size
    };
    void EndEdge();
    double Shown(std::size_t column) const;
    double Leading(std::size_t column) const;
    Limits LimitsOf(std::size_t divider) const;
    double Least() const;
    double Line(std::size_t divider) const;
    double Lines() const;
    void Share();
    std::vector<SplitColumn> columns_;
    std::vector<double> preferred_, widths_;
    std::vector<bool> collapsed_, byWindow_;
    std::vector<Runtime::AnimatedValue> open_;   // 1 open, 0 collapsed
    double width_ = 0.0;
    std::optional<Drag> drag_;
    std::optional<Growing> growing_;
    std::optional<Edge> edge_;
    bool fullScreen_ = false, transient_ = false;
};

} // namespace Glassier::Components
