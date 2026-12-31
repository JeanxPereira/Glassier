#pragma once

#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// A paragraph of text broken into lines for a width (M3's Liquid Glass preview), Glassier's own. SwiftUI's Text breaks lines in
// CoreText's typesetter (a line break by the Unicode line-breaking algorithm over the font's advances); that is not read. The
// paragraph is broken greedily at spaces over a LabelMeasure, a word wider than the line left whole, and every layout names it:
//   ParagraphBreaking   lines are broken at spaces by measured width (not CoreText's typesetter); no hyphenation, no trailing
//                       whitespace trimming beyond the break itself, a line is as tall as the measure's cell.
namespace Glassier::Components {

struct ParagraphLine {
    std::string text;
    Size size;
};

struct ParagraphLayout {
    std::vector<ParagraphLine> lines;
    Size size;               // the widest line, every line's height
    double lineHeight = 0.0; // one line's height (the measure's cell at the point size)
};

// `utf8` broken for `width` points at `pointSize`, as `measure` sizes it at the display scale `scale`; the seams the layout rests
// on are appended to `seams`.
ParagraphLayout LayoutParagraph(const LabelMeasure& measure, const std::string& utf8, double pointSize, double scale, double width,
                                std::vector<std::string>& seams);

// Where a line of `utf8` may end, as bytes: at a space, which goes with neither line, and, where Chinese, Japanese or a script without spaces is
// written, wherever the Unicode line breaking algorithm says (ICU's, with its dictionaries). Between two syllables of Korean it does not:
// UIKit's standard strategy keeps its words whole (outside: Apple's documentation, not read in the binary).
std::vector<std::size_t> LineBreaks(const std::string& utf8);

// A Text with a line limit, 0 for none: broken at LineBreaks by width, but a word wider than the line goes on in the next one, and the last line the limit
// leaves cut at its end with an ellipsis, as CoreText's TTruncator cuts it. A Text's hyphenation is not carried (seam ParagraphBreaking).
std::vector<std::string> LimitedLines(const LabelMeasure& measure, const std::string& utf8, double pointSize, bool semibold, double scale, double width, std::size_t limit);
// The same at a weight, or in a face.
using TextWeight = Text::FontWeight;
std::vector<std::string> LimitedLines(const LabelMeasure& measure, const std::string& utf8, double pointSize, const Text::TextFace& face, double scale, double width, std::size_t limit);
std::vector<std::string> LimitedLines(const LabelMeasure& measure, const std::string& utf8, double pointSize, TextWeight weight, double scale, double width, std::size_t limit);

} // namespace Glassier::Components
