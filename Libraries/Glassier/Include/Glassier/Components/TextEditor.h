#pragma once

#include <Glassier/Components/AttributedString.h>
#include <Glassier/Components/FindNavigator.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/TextField.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// SwiftUI's TextEditor: a text of many lines that is written in, an NSTextView in a scroll view of its own (Notes: AppKit\TextEditor26B131.md). It
// takes the space it is offered, breaks its lines at words for its width, 5 points in from its sides, and scrolls to keep the caret in sight.
//
//     TextEditor(notes)
//
// Return begins another paragraph, Tab types a tab; the arrows up and down keep the caret's place across; Home and End go to the ends of a
// line, with Control to the ends of the text. The other keys are a text field's. Control+F opens a find bar over it (FindNavigator.h).
//
//     TextEditor(document, {.selection = selection})
//
// of an AttributedString writes a text whose parts have looks of their own (AttributedString.h): what is typed looks as what is before it, Control+B, I and U
// turn bold, italic and the underline on and off, as the Font menu under the other button does, and undoing goes over looks as over letters. What
// is copied keeps its looks where it is pasted in a program's own editors. A click on a link opens it (OpenURLAction, WindowActions.h).
//
// Open seams of those: TextEditorRichPasteboard (looks do not come from other programs or go to them).
// Open seams: TextEditorFont (the font it has where the environment has none: AppKit's user font, whose face and size are not read; here the system's at 13),
// TextEditorDisabled (how it looks when it cannot be written in: here as ever), TextEditorSelectionEnds (outside: that
// the selection of whole lines goes on to the side), TextEditorTabs (outside: a tab every 28 points).
namespace Glassier::Components {

inline constexpr double TextEditorLinePadding = 5.0;
inline constexpr double TextEditorTabWidth = 28.0;

// A text broken into lines for a width. Only the paragraphs that changed are measured again.
class TextLines {
public:
    // How a part of the text is written, to a byte from the end of the part before it; `style` is the caller's own word for the rest of its look.
    struct Span {
        std::size_t end = 0;
        double pointSize = 13.0;
        Text::TextFace face = {};
        std::uint32_t style = 0;
        bool operator==(const Span&) const = default;
    };
    // What stands between two tabs of a line in one span, its bytes the text's.
    struct Run {
        std::size_t from = 0, to = 0;
        double x = 0.0;
        std::vector<double> offsets;   // before each byte of it
        LinePlaces places;
        Span span;                      // its `end` of no meaning here
        double height = 0.0, ascent = 0.0;
    };
    // As high as the highest ascent in it and the lowest descent; its runs stand on one baseline.
    struct Line {
        std::size_t from = 0, to = 0;   // its break belongs to neither line
        std::vector<Run> runs;
        double x = 0.0, width = 0.0;    // where it begins: a line read from right to left ends at the right side
        double top = 0.0, height = 0.0, ascent = 0.0;
        bool ends = false;              // its paragraph ends with it
    };
    // A caret's place between two lines of a paragraph is the second's start, or the first's end.
    struct Place {
        std::size_t at = 0;
        bool before = false;
    };

    void Lay(const std::string& text, const LabelMeasure& measure, double pointSize, double scale, double width);
    // The spans go to the text's end; none for a text without any.
    void Lay(const std::string& text, const std::vector<Span>& spans, const LabelMeasure& measure, double scale, double width);
    std::size_t Count() const { return count_; }
    // The first line's.
    double LineHeight() const { return lineHeight_; }
    double Height() const { return height_; }
    double Width() const { return width_; }
    // A line, its bytes the text's.
    Line At(std::size_t index) const;
    std::size_t LineOf(Place place) const;
    // The line a height of the text is in, the first and the last for what is past them.
    std::size_t RowAt(double y) const;
    static double X(const Line& line, std::size_t at);
    // The place nearest a point of the text.
    Place Nearest(Point point) const;
    static std::size_t NearestIn(const Line& line, double x);
    // What of a line from one byte to another is covered, as lefts and rights.
    static std::vector<std::pair<double, double>> Covered(const Line& line, std::size_t from, std::size_t to);

private:
    struct Paragraph {
        std::string text;
        std::vector<Span> spans;
        std::vector<Line> lines;   // their bytes and their tops the paragraph's
    };
    struct Placed {
        std::shared_ptr<const Paragraph> paragraph;
        std::size_t from = 0, firstLine = 0;
        double top = 0.0;
    };
    std::shared_ptr<const Paragraph> Break(std::string text, std::vector<Span> spans, const LabelMeasure& measure) const;
    const Placed& ParagraphOf(std::size_t line) const;
    std::vector<Placed> paragraphs_;
    std::size_t count_ = 0;
    double lineHeight_ = 0.0, height_ = 0.0, width_ = 0.0, scale_ = 0.0;
};

// The looks a text's styles are the numbers of, the first of them that of a text that says nothing.
struct TextLooks {
    std::vector<TextAttributes> all = {TextAttributes{}};
    std::uint32_t Of(const TextAttributes& look);
};

// What an editor keeps between descriptions.
struct TextEditorModel : TextFieldModel {
    TextLines lines;
    std::shared_ptr<ScrollModel> scroller = std::make_shared<ScrollModel>();
    std::optional<double> across;   // the x the arrows up and down keep
    bool before = false;            // the caret is at a line's end, not at the start of the next one (TextLines::Place)
    std::string link;               // the one the press began on
    std::uint64_t shown = 0;        // the move whose caret was last scrolled to
    std::shared_ptr<FindModel> find = std::make_shared<FindModel>();
    TextLooks looks;
    Runtime::StyleSpans givenStyles;
    std::optional<AttributedTextSelection> selection;       // as the program was last told it, or told it
    std::function<void(AttributedTextSelection)> select;   // and how it is told
    // The text is the program's now.
    void Give() { given = editor.Text(), givenStyles = editor.Styles(); }
    // The caret or the selection may be another.
    void Tell();
};

struct TextEditorOptions {
    std::optional<double> pointSize = {};   // none: the environment's font
    bool background = true;                 // scrollContentBackground: textBackgroundColor behind the text
    std::optional<Runtime::Binding<AttributedTextSelection>> selection = {};   // what is selected, told and changed by the program
};
struct TextEditorView {
    std::string text;
    std::function<void(std::string)> action;
    TextEditorOptions options = {};
    std::optional<AttributedString> rich = {};   // the text with its looks, in place of `text`, and who is told of it
    std::function<void(AttributedString)> richAction = {};
    Runtime::State<std::uint64_t> revision = std::uint64_t{0};
    Runtime::State<bool> focused = false;
    Runtime::State<std::shared_ptr<TextEditorModel>> model = std::make_shared<TextEditorModel>();
    // The find bar, when no binding of the program's opens it, and who it gives the focus to.
    Runtime::State<bool> finding = false, replacing = false, searchFocused = false, textFocused = false;
    Runtime::Element body();
};
inline constexpr const char* TextEditorKind = "TextEditor";

Runtime::Element TextEditor(std::string text, std::function<void(std::string)> action, TextEditorOptions options = {});
//@own: the binding's value and its write
inline Runtime::Element TextEditor(Runtime::Binding<std::string> text, TextEditorOptions options = {}) { return TextEditor(*text, text.Setter(), std::move(options)); }

Runtime::Element TextEditor(AttributedString text, std::function<void(AttributedString)> action, TextEditorOptions options = {});
//@own: the binding's value and its write
inline Runtime::Element TextEditor(Runtime::Binding<AttributedString> text, TextEditorOptions options = {}) { return TextEditor(*text, text.Setter(), std::move(options)); }

} // namespace Glassier::Components
