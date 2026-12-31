#pragma once

#include <Glassier/Types.h>

#include <span>
#include <vector>

// CoreUI's automatic centring of a symbol inside an encapsulation shape (-[CUINamedVectorGlyph
// resolveAutomaticWithConfig:adjustX:adjustY:sizeAdjustment:], sub_18F2F5D14). Read on 26B131 in Glassier-Evidence
// Notes/Settings/SettingsWindow26B131.md, section 39 (centre fit).
namespace Glassier::Symbol {

// The convex hull of `points` (Andrew's monotone chain), counter-clockwise in a y-up sense.
std::vector<Point> ConvexHull(std::span<const Point> points);

// The offset that moves a glyph, already placed with its metric centre on the centre of `rect` (its flattened points in
// `glyph`, y down), away from the encapsulation shape's nearest edges: the continuous rounded rect `rect` of corner `radius`,
// sampled every (w + h) / 100, each sample weighted by how much nearer the glyph's hull it lies than the mean and pushed along
// the shape's inward normal. Zero where the hull's distances are not finite.
Point EncapsulationOffset(std::span<const Point> glyph, Rect rect, double radius, bool adjustX, bool adjustY);

// The offset and the scale of a glyph fitted with its size adjusted (sizeAdjustment 2, a representative point size `pointSize`):
// when the hull comes nearer the shape than 0.2 of it, the glyph shrinks so the nearest sample keeps a margin, and the offset
// shrinks with it.
struct EncapsulationFit {
    Point offset;
    double scale = 1.0;
};
EncapsulationFit FitEncapsulated(std::span<const Point> glyph, Rect rect, double radius, double pointSize);

} // namespace Glassier::Symbol
