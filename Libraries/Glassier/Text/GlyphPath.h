#pragma once

#include <Glassier/Text/FontFace.h>
#include <Glassier/Types.h>

#include <optional>
#include <vector>

namespace Glassier::Text {

// One piece of a glyph's outline, in pixels with y up from the baseline.
struct GlyphSegment {
    enum class Kind { Move, Line, Quad, Cubic, Close };
    Kind kind{};
    Point points[3]{};
};
using GlyphPath = std::vector<GlyphSegment>;

// The map of y that brings the tops of "o" and "X" onto whole rows, for text of 7 to 18 pixels.
struct AutohintTransform {
    double stemEnd{};                                      // up to here, the bottom stems, nothing moves
    double lowerTop{}, lowerRow{};                         // the top of "o" and where it lands
    double stemStart{}, stemRow{};                         // the band under the top of "X", moved without being stretched
    double upperTop{}, upperRow{};                         // the top of "X" and where it lands
    double lowerSlope{}, middleSlope{}, aboveSlope{};
    double Apply(double y) const;
};

// How far a glyph's outline grows, in pixels, for text of a colour and a size.
double FontDilation(const Color& color, double pixelSize);

// None when the size takes none or the face lacks the reference glyphs.
std::optional<AutohintTransform> MakeAutohintTransform(FontFace& face, double pixelSize, double dilation);

// The outline of a glyph, unhinted, placed at a fraction of a pixel.
GlyphPath LoadGlyphPath(FontFace& face, std::uint32_t glyph, double pixelSize, Point fraction);

GlyphPath OrientGlyphPath(GlyphPath path);
GlyphPath DilateGlyphPath(const GlyphPath& path, double width, double height);
void AutohintGlyphPath(GlyphPath& path, const AutohintTransform& transform);

} // namespace Glassier::Text
