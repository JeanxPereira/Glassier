#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/Font.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Runtime/View.h>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// SwiftUI's Text in the system font, as the buttons' labels are measured and drawn (LabelMeasure.h): a line where it has room for it, else
// broken at its words into the lines that the width asks for and the height and the line limit let it have, the last cut with an ellipsis
// where there are more. Its colour is a hierarchical level of the label colours. Notes: SwiftUICore\TextLayout26B131.md.
namespace Glassier::Components {

struct TextBlockDrawing;

// A part of a text and its colour: a hierarchical level's, or one of its own.
struct TextRun {
    std::string text;
    HierarchicalLevel level = HierarchicalLevel::Primary;
    std::optional<Color> color = {};
    bool operator==(const TextRun&) const = default;
};

// A run as it is drawn: the byte it ends before, from the end of the one before it.
struct TextRunColor {
    std::size_t end = 0;
    Color color;
};

// The part of a text that is selected, in bytes, and what is behind it.
struct TextMark {
    std::size_t from = 0, to = 0;
    Color color;
};

struct TextDrawing {
    std::string text;
    double pointSize = 13.0;
    Color color;
    Text::TextFace face;
    Size whole;                                      // the text in one line
    std::shared_ptr<const TextBlockDrawing> lines;   // its lines where that does not fit; null without a measure
    std::vector<TextRunColor> runs = {};             // none: the whole in `color`
    std::optional<TextMark> marked = {};
    TextRule underline = {}, strikethrough = {};
};

struct TextView {
    std::string text;
    std::optional<double> pointSize = {};   // none: the environment's font, and its weight; the body's where nothing is said
    HierarchicalLevel level = HierarchicalLevel::Primary;
    std::optional<FontWeight> weight = {};  // of its own
    std::vector<TextRun> runs = {};   // what the text is made of, where it is of more than one colour
    Runtime::Element body() const;
    // The text as its leaf, which body() makes.
    Runtime::LeafOptions Leaf() const;
    bool operator==(const TextView&) const = default;
};

// textSelection(_:) in the environment (Element::TextSelection): whether the texts in the view may be selected with the pointer and copied.
struct TextSelectionKey {
    using Value = bool;
    static Value DefaultValue() { return false; }
};

Runtime::Element Text(std::string text, std::optional<double> pointSize = {}, HierarchicalLevel level = HierarchicalLevel::Primary);
// Texts one after another as one, each in its colour (Text + Text): broken into lines and cut as a whole.
Runtime::Element Text(std::vector<TextRun> runs, std::optional<double> pointSize = {});
// The same line in the semibold.
Runtime::Element SemiboldText(std::string text, std::optional<double> pointSize = {}, HierarchicalLevel level = HierarchicalLevel::Primary);
// The same line in the bold.
Runtime::Element BoldText(std::string text, std::optional<double> pointSize = {}, HierarchicalLevel level = HierarchicalLevel::Primary);
// The same line in the medium.
Runtime::Element MediumText(std::string text, std::optional<double> pointSize = {}, HierarchicalLevel level = HierarchicalLevel::Primary);

inline constexpr const char* TextKind = "Text";

// A text of a draw list in one line as a part, at its place under the opacity and the clip around it.
ControlOverlay TextPart(const Runtime::DrawItem& item, Point origin);
// The same as a part for each of its lines.
void AppendText(const Runtime::DrawItem& item, Point origin, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
