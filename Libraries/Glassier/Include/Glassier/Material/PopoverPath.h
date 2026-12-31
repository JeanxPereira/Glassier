#pragma once

#include <array>
#include <vector>

#include <Glassier/Material/ContinuousCorner.h>
#include <Glassier/Types.h>

// The shape of a popover as CoreUI builds it for NSPopoverFrame's glass: CoreGraphics' continuous rounded rectangle, the arrow of three
// tangent arcs, and the weld of the arrow into the corner curves beside it.
// Notes: CoreUI\PopoverPathGeometry26B131.md, AppKit\Popover26B131.md.
namespace Glassier::Material {

// A cubic, its start with it.
struct Cubic {
    Point p0, c1, c2, p3;
};

// NSPopoverFrame's anchor size (27.5 x 13 under the Solarium look) and its glass's corner radius (20).
inline constexpr double kPopoverArrowWidth = 27.5;
inline constexpr double kPopoverArrowHeight = 13.0;
inline constexpr double kPopoverCornerRadius = 20.0;

// The side of the popover the arrow is on, as the popover is seen: AppKit's internal anchor edge.
enum class PopoverEdge { Left = 0, Bottom = 1, Right = 2, Top = 3, None = 1000 };

// The twelve cubics of CGPathCreateWithContinuousRoundedRect's path for radii strictly between 0 and half the sides, in its order:
// the corners at (minX, minY), (maxX, minY), (maxX, maxY), (minX, maxY), three curves each; the straight sides are between them.
std::array<Cubic, 12> CGContinuousRoundedRectCubics(Rect rect, double cornerWidth, double cornerHeight);

// CGPathAddArcToPoint from `from`: the cubics of the arc (a quarter each, then the remainder); the line CoreGraphics draws to the arc's
// start is from `from` to the first cubic's p0.
std::vector<Cubic> CGArcToPoint(Point from, Point tangent1End, Point tangent2End, double radius);

// The popover's contour for a frame (points, y down, the arrow's margin of `arrowHeight` inside it on every side). `position` is the
// arrow's centre along its side, from the frame's left for a top or bottom arrow and from its top for a left or right one; it is
// clamped as CoreUI clamps it. Closed by a last Line. PopoverEdge::None gives the body alone.
std::vector<PathSegment> PopoverPath(Rect frame, PopoverEdge edge, double position, double arrowWidth = kPopoverArrowWidth,
                                     double arrowHeight = kPopoverArrowHeight, double radius = kPopoverCornerRadius);

// +[NSPopoverFrame frameRectForContentRect:]: the content outset by ceil(the arrow's height) on every side; the content inset measured
// from the appearance's catalogs is zero (AppKit\PopoverContentInset26B131.md).
Rect PopoverFrameForContent(Rect content, double arrowHeight = kPopoverArrowHeight);

} // namespace Glassier::Material
