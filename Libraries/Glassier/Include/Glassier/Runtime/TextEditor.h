#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// A line of text being edited, or a text of many, Glassier's own: a UTF-8 string, a selection of whole user-perceived characters, an input method's
// composition and an undo history. It knows no font and no key: a control turns its input into these calls. Its parts may have styles, which are
// numbers to it: what is typed takes that of what is beside it, and the history has them too.
namespace Glassier::Runtime {

// The byte index of the character boundary after and before `at`. A character is a code point with the marks, joiners, variation selectors
// and modifiers after it, and a pair of regional indicators (the rules of Unicode's extended grapheme clusters a line of text meets; not
// the whole algorithm).
std::size_t NextCharacter(const std::string& utf8, std::size_t at);
std::size_t PreviousCharacter(const std::string& utf8, std::size_t at);
// The end of the word after `at` and the start of the one before it: letters, digits and everything past ASCII are a word's.
std::size_t NextWord(const std::string& utf8, std::size_t at);
std::size_t PreviousWord(const std::string& utf8, std::size_t at);

// A style from the end of the one before it to a byte.
struct StyleSpan {
    std::size_t end = 0;
    std::uint32_t style = 0;
    bool operator==(const StyleSpan&) const = default;
};
using StyleSpans = std::vector<StyleSpan>;

class TextEditor {
public:
    enum class Step { Character, Word, Line };   // a Line is the paragraph in a text of many

    // Line breaks and tabs are kept in what is typed, one line feed each.
    void SetMultiline(bool on) { multiline_ = on; }

    const std::string& Text() const { return text_; }
    // Another text from outside: the caret goes to its end and the history is dropped. The same text changes nothing.
    void SetText(std::string text);
    // The same with styles. Where the text is the one here and only styles differ, that is a change that Undo takes back, and the selection stays.
    void SetText(std::string text, StyleSpans styles);

    // The styles of the text, in the order of its bytes to its end.
    const StyleSpans& Styles() const { return styles_; }
    // Those of a part, from its beginning.
    StyleSpans StylesOf(std::size_t from, std::size_t to) const;
    // Another style for each that the selection has; for what is typed next where nothing is selected.
    void Restyle(const std::function<std::uint32_t(std::uint32_t)>& change);
    // What is typed now is in this style: that of the selection's first character, else of the one before the caret in its paragraph.
    std::uint32_t TypingStyle() const;
    // Where it is not that of what is beside it.
    std::optional<std::uint32_t> TypedStyle() const { return typedStyle_; }

    std::size_t Caret() const { return head_; }
    std::size_t SelectionStart() const { return anchor_ < head_ ? anchor_ : head_; }
    std::size_t SelectionEnd() const { return anchor_ < head_ ? head_ : anchor_; }
    bool HasSelection() const { return anchor_ != head_; }
    std::string Selected() const { return text_.substr(SelectionStart(), SelectionEnd() - SelectionStart()); }

    void PlaceCaret(std::size_t at, bool extend);
    void SelectWordAt(std::size_t at);
    // The paragraph with its line break; the whole of a line.
    void SelectParagraphAt(std::size_t at);
    void SelectAll();
    void Move(Step step, bool forward, bool extend);

    // Each changes the text in place of the selection; control characters are dropped. False when nothing changed.
    bool Insert(const std::string& utf8);
    // The same in styles of its own.
    bool Insert(const std::string& utf8, const StyleSpans& styles);
    bool Delete(Step step, bool forward);

    // The composition replaces the selection, then itself at each call; an empty one takes it away. Insert while composing puts the text
    // in its place. The history does not see it.
    void Compose(const std::string& utf8, std::size_t caret);
    // The composition's bytes in Text(), none without one.
    std::optional<std::pair<std::size_t, std::size_t>> Composition() const;

    bool Undo();
    bool Redo();

private:
    // What a change took away and put in its place, and the selection before it.
    struct Change {
        std::size_t at = 0;
        std::string gone, come;
        std::size_t anchor = 0, head = 0;
        StyleSpans goneStyles = {}, comeStyles = {};
        bool restyles = false;   // the text is the same
    };
    // The text as it is typed or pasted here.
    std::string Kept(const std::string& utf8) const;
    void Replace(std::size_t from, std::size_t to, const std::string& with, const StyleSpans* styles = nullptr);
    void Record(Change change);
    // The styles with others in place of a part's; to be told before the text changes.
    void PutStyles(std::size_t from, std::size_t to, const StyleSpans& with);

    std::string text_;
    std::size_t anchor_ = 0, head_ = 0;
    std::size_t composedAt_ = 0, composed_ = 0;   // the composition's place and length
    std::string replaced_;                         // what the composition took the place of
    StyleSpans styles_, replacedStyles_;
    std::optional<std::uint32_t> typedStyle_;       // of what is typed next, where it is not that beside it
    std::vector<Change> undo_, redo_;
    bool typing_ = false;                          // the last change goes on: what is typed at its end, or taken back there, joins it
    bool multiline_ = false;
};

} // namespace Glassier::Runtime
