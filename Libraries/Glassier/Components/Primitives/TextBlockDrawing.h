#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/Paragraph.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Runtime/View.h>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// What a text of several lines is drawn from: the lines it had at each size it was laid out in. It is the payload of a TextBlock's leaf, and
// what a Text keeps for a place its line does not fit in.
namespace Glassier::Components {

struct TextBlockDrawing {
    ControlOverlay look;
    TextBlockStyle style;
    std::optional<TextCaret> caret;
    std::shared_ptr<const LabelMeasure> measure;
    double scale = 1.0;
    double least = 1.0;     // the smallest part of its size the text may shrink to, below 1
    bool bounded = false;   // only the lines that the proposed height has room for, one at the least, as a Text's
    std::vector<TextRunColor> runs;   // the text's colours; none: the look's
    std::optional<TextAlignment> alignment;   // each line at its own width in the leaf's; nullopt leaves them as wide as the leaf
    struct Laid {
        Size size;
        std::vector<std::string> lines;
        double pointSize = 0.0, textHeight = 0.0, lineHeight = 0.0, spacing = 0.0;
        // From a line's top to the next one's.
        double Pitch() const { return lineHeight + spacing; }
    };
    struct Kept {
        double width = 0.0, height = 0.0;   // proposed
        Laid laid;
    };
    mutable std::vector<Kept> laid;

    // The lines for a proposal, kept.
    const Laid& In(double width, double height) const;
    // The same, infinity for what is not proposed.
    const Laid& For(const Runtime::ProposedSize& proposal) const;
    // The lines of the size the leaf was given: the ones laid out at it, else broken for it.
    const Laid& Of(const Size& size) const;
    // Whether the lines end before the text does for want of room, and not at the line limit.
    bool Cut(const Laid& of) const;
    // Where in the text each of the lines begins.
    std::vector<std::size_t> Starts(const Laid& of) const;
    // The byte of the text nearest a point of the leaf, whose lines these are, as wide as `width`.
    std::size_t ByteAt(const Laid& of, double width, Point point, bool mirrored) const;
    // Where a line begins in a leaf as wide as `width`, and how wide it is.
    std::pair<double, double> Across(const std::string& line, double pointSize, double width) const;
    // A line's carets in the weight.
    std::vector<double> Offsets(const std::string& line, double pointSize) const;

private:
    double WidthOf(const std::string& line, double pointSize) const;
    Laid At(double pointSize, double width, std::size_t limit) const;
    bool Oversized(double pointSize, double width, double height) const;
    double Fitted(double width, double height) const;
};

// A line of the text, which begins at its byte `from`, as a part for each of its runs in place of `whole`, the part of the line. What the line has more
// than the text does, an ellipsis at its end, is in the colour of the run it cuts. Seam RunShaping: each run is shaped by itself, so letters do not join across two.
void AppendRuns(const TextBlockDrawing& drawing, const ControlOverlay& whole, std::size_t from, bool mirrored, std::vector<ControlOverlay>& parts);

// What of the lines is marked, behind them.
void AppendMark(const TextBlockDrawing& drawing, const TextBlockDrawing::Laid& laid, const TextMark& mark, const Runtime::DrawItem& item, Point origin, std::vector<ControlOverlay>& parts);

// The lines at their places, the insertion point in the line that holds it.
void AppendTextBlock(const TextBlockDrawing& drawing, const Runtime::DrawItem& item, Point origin, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
