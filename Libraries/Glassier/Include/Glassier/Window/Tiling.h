#pragma once

#include <Glassier/Types.h>

#include <optional>
#include <span>
#include <vector>

// Where the zoom button's menu puts a window, as WindowManager works it out (Notes: WindowManager\WindowTiling26B131.md; the positions'
// numbers in AppKit\ZoomButtonMenu26B131.md, section 2). Frames are in the unit the caller works in (the host passes device pixels),
// y down; no window and no time but the spring's.
//
// Seams: TiledRatio (two halves whose shared edge was moved are asked for half and half again), TiledRetile (a change of the screen leaves
// tiled windows where they are), TilingLegality (each section compares edges of its own; here all four).
namespace Glassier::Window {

enum class TilingPosition {
    Top = 1, Left = 2, Bottom = 3, Right = 4, Center = 5, Fill = 6, Untile = 7,
    TopLeft = 8, TopRight = 9, BottomLeft = 10, BottomRight = 11,
    LeftAndRight = 12, RightAndLeft = 13, TopAndBottom = 14, BottomAndTop = 15, Quarters = 16,
    LeftThreeUp = 18, RightThreeUp = 19, TopThreeUp = 20, BottomThreeUp = 21,
};

// The parts of the screen a tiled window takes.
enum class TilingSection { TopLeft, TopRight, BottomLeft, BottomRight, Left, Right, Top, Bottom, Fill };

// What a position asks: the window's own section, and those the windows behind it take. Quarters names none for the window: it is one of
// the four. Nothing at all for Center and Untile.
struct TilingPlan {
    std::optional<TilingSection> own;
    std::vector<TilingSection> others;
    bool operator==(const TilingPlan&) const = default;
};
TilingPlan TilingPlanOf(TilingPosition position);

// The space between tiled windows and around them: EnableTiledWindowMargins is off by default (it would be 8 points, TiledWindowSpacing).
inline constexpr double TiledSpacing = 0.0;

// A section's frame in the screen's visible part, no smaller than `least`: a window that does not fit keeps the edges the section is
// attached to.
Rect TiledFrame(TilingSection section, const Rect& area, double spacing, Size least = {});
Rect CenteredFrame(Size window, const Rect& area);
// Whether a window tiled there still is: within `tolerance` of the frame (8 points).
bool StillTiled(const Rect& window, const Rect& tiled, double tolerance);

// Which of `sections` each window takes, by the middles of their frames: the way that moves them least in all. More sections than windows
// leaves some empty; there are never more windows.
std::vector<TilingSection> AssignSections(std::span<const Point> windows, std::span<const TilingSection> sections, const Rect& screen);

// How much of the way a tiled window has gone, 0 to 1, `seconds` after it set out.
double TilingFraction(double seconds);

} // namespace Glassier::Window
