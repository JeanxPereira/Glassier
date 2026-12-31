#pragma once

#include <Glassier/Material/ContinuousCorner.h>
#include <Glassier/Text/FontFace.h>
#include <Glassier/Text/Shaper.h>
#include <Glassier/Types.h>

#include <vector>

namespace Glassier::Text {

// The outlines of a shaped line's glyphs as one path, in points, y down, `origin` the line's (its baseline, left). The contours are the
// font's own: a glyph may lay one over another, and the non-zero rule fills them. Empty for a line without outlines.
std::vector<Material::PathSegment> LinePath(FontFace& face, const ShapedLine& line, double pointSize, Point origin);

} // namespace Glassier::Text
