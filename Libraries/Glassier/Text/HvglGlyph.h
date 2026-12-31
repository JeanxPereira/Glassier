#pragma once

#include "GlyphPath.h"

#include <cstdint>
#include <span>

namespace Glassier::Text {

// A glyph of a hierarchical variable font: Apple's `hvgl` table (version 3.1), a tree of parts whose points and whose places vary, as libhvf
// draws it (Notes: CoreText\HierarchicalGlyphs26B131.md). `coordinates` are the font's normalized ones, after avar, in fvar's order. In pixels,
// `scale` to the font unit; empty for a glyph without an outline and for a table that does not hold what it says.
GlyphPath HvglGlyphPath(std::span<const std::uint8_t> table, std::uint32_t glyph, std::span<const float> coordinates, double scale, Point fraction);

} // namespace Glassier::Text
