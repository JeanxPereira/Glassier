#pragma once

#include <Glassier/Text/FontFace.h>
#include <Glassier/Text/Shaper.h>
#include <Glassier/Types.h>

namespace Glassier::Text {

struct RasterOptions {
    double pointSize{};
    double scale{1.0};           // device pixels per point
    Color color{0, 0, 0, 1};     // straight alpha; coverage multiplies its alpha
    // Offset of the line's origin from the pixel grid, in pixels.
    Point subpixelOrigin{};
    // A width in points: the glyphs' outlines stroked by it, half on each side of the edge with round joins, instead of filled
    // (kCTStrokeWidthAttributeName over 0, under kCGLineJoinRound).
    double stroke{};
};

struct LineImage {
    Image image;     // premultiplied, coverage in alpha
    Point origin;    // where the line's origin (baseline, left) sits in image, in pixels
};

// The line as CoreGraphics draws it: outlines grown a little by the text's luminance, small sizes brought to whole rows at the tops of the
// letters, each glyph at one of a few places within the pixel, composited source-over by coverage.
LineImage RasterizeLine(FontFace& face, const ShapedLine& line, const RasterOptions& options);

} // namespace Glassier::Text
