#pragma once

#include "GlyphPath.h"

#include <cstdint>
#include <vector>

namespace Glassier::Text {

// A glyph's coverage: `left` is the first column's, `top` the row line over the first row, in pixels with y up from the baseline.
struct GlyphCoverage {
    int left{}, top{}, width{}, height{};
    std::vector<std::uint8_t> bytes;   // the rows from the top, width bytes each
};

// The exact area each pixel has under the outline, saturated where it overlaps itself.
GlyphCoverage CoverGlyphPath(const GlyphPath& path);

} // namespace Glassier::Text
