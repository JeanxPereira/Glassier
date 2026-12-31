#pragma once

#include <Glassier/Material/ContinuousCorner.h>
#include <Glassier/Text/FontFace.h>
#include <Glassier/Text/Shaper.h>

#include <span>
#include <string_view>
#include <utility>
#include <vector>

namespace Glassier::Text {

// Where the outline of a glyph goes through a band, as lefts and rights from the left: `high` and `low` its edges' y, y down, `high` the smaller. What is
// joined past the low edge, as the tail of a g is, is one place.
std::vector<std::pair<double, double>> GlyphCrossings(std::span<const Material::PathSegment> glyph, double high, double low);

// The same of a line's glyphs, one glyph after another, in points from the line's origin, whose baseline is at 0. CoreText parts an underline around none of
// a Chinese character, a Hangul syllable or a katakana.
std::vector<std::pair<double, double>> LineCrossings(FontFace& face, std::string_view utf8, const ShapedLine& line, double pointSize, double high, double low);

// The stretches of an underline `width` wide and `thick` thick that is parted around them: as far from each as it is thick, and none
// shorter than three quarters of that.
std::vector<std::pair<double, double>> PartedLine(const std::vector<std::pair<double, double>>& crossings, double width, double thick);

} // namespace Glassier::Text
