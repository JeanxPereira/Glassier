#include <Glassier/Runtime/TextEditor.h>

#include <algorithm>
#include <cstdint>
#include <utility>

namespace Glassier::Runtime {

namespace {

//@own: the code point at a byte and how many bytes it takes; a malformed byte is one of its own
std::pair<std::uint32_t, std::size_t> CodePoint(const std::string& s, std::size_t at) {
    const auto byte = [&](std::size_t i) { return static_cast<std::uint32_t>(static_cast<unsigned char>(s[i])); };
    const std::uint32_t a = byte(at);
    const std::size_t size = a >= 0xF0 ? 4 : a >= 0xE0 ? 3 : a >= 0xC0 ? 2 : 1;
    if (size == 1 || at + size > s.size()) return {a, 1};
    std::uint32_t c = a & (0xFFu >> (size + 1));
    for (std::size_t i = 1; i < size; ++i) {
        if ((byte(at + i) & 0xC0) != 0x80) return {a, 1};
        c = (c << 6) | (byte(at + i) & 0x3F);
    }
    return {c, size};
}

//@own: whether a code point belongs to the character before it
bool Extends(std::uint32_t c) {
    return (c >= 0x0300 && c <= 0x036F) || (c >= 0x0483 && c <= 0x0489) || (c >= 0x0591 && c <= 0x05BD) || (c >= 0x064B && c <= 0x065F) ||
           (c >= 0x093A && c <= 0x094F && c != 0x093D) || (c >= 0x0E34 && c <= 0x0E3A) || (c >= 0x0E47 && c <= 0x0E4E) || (c >= 0x1AB0 && c <= 0x1AFF) ||
           (c >= 0x1DC0 && c <= 0x1DFF) || c == 0x200D || (c >= 0x20D0 && c <= 0x20FF) || (c >= 0x3099 && c <= 0x309A) || (c >= 0xFE00 && c <= 0xFE0F) ||
           (c >= 0xFE20 && c <= 0xFE2F) || (c >= 0x1F3FB && c <= 0x1F3FF) || (c >= 0xE0020 && c <= 0xE007F) || (c >= 0xE0100 && c <= 0xE01EF);
}

//@own: whether a byte is part of a word
bool WordByte(char c) {
    const auto b = static_cast<unsigned char>(c);
    return b >= 0x80 || (b >= '0' && b <= '9') || (b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') || b == '_';
}

//@own: one line's worth of a string: no control characters
std::string OneLine(const std::string& s) {
    std::string out;
    for (const char c : s)
        if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F) out += c;
        else if ((c == '\n' || c == '\t') && !out.empty() && out.back() != ' ') out += ' ';
    while (!out.empty() && (s.back() == '\n' || s.back() == '\r') && out.back() == ' ') out.pop_back();
    return out;
}

constexpr std::size_t kHistory = 200;

} // namespace

//@own: the boundary after a byte index
std::size_t NextCharacter(const std::string& s, std::size_t at) {
    if (at >= s.size()) return s.size();
    auto [c, size] = CodePoint(s, at);
    at += size;
    const auto regional = [](std::uint32_t v) { return v >= 0x1F1E6 && v <= 0x1F1FF; };
    if (regional(c) && at < s.size())
        if (const auto [d, n] = CodePoint(s, at); regional(d)) at += n;
    while (at < s.size()) {
        const auto [d, n] = CodePoint(s, at);
        if (!Extends(d) && c != 0x200D) break;   // after a joiner the next code point is the same character's
        at += n;
        c = d;
    }
    return at;
}

//@own: the boundary before a byte index, found from the start of its line: the rules run forward
std::size_t PreviousCharacter(const std::string& s, std::size_t at) {
    at = std::min(at, s.size());
    if (at > 0 && s[at - 1] == '\n') return at - 1;
    const std::size_t line = at == 0 ? std::string::npos : s.rfind('\n', at - 1);
    std::size_t before = line == std::string::npos ? 0 : line + 1;
    for (std::size_t i = before; i < at && i < s.size();) {
        before = i;
        i = NextCharacter(s, i);
    }
    return before;
}

//@own: past what is no word, then to the word's end
std::size_t NextWord(const std::string& s, std::size_t at) {
    while (at < s.size() && !WordByte(s[at])) ++at;
    while (at < s.size() && WordByte(s[at])) ++at;
    return at;
}

//@own: back past what is no word, then to the word's start
std::size_t PreviousWord(const std::string& s, std::size_t at) {
    at = std::min(at, s.size());
    while (at > 0 && !WordByte(s[at - 1])) --at;
    while (at > 0 && WordByte(s[at - 1])) --at;
    return at;
}

//@own: the caller's text taken when it is another
void TextEditor::SetText(std::string text) {
    if (text == text_ || composed_ != 0) return;
    text_ = std::move(text);
    styles_ = text_.empty() ? StyleSpans{} : StyleSpans{{text_.size(), 0}};
    anchor_ = head_ = text_.size();
    undo_.clear(), redo_.clear();
    typing_ = false, typedStyle_.reset();
}

namespace {

//@own: a style to a byte, joined with one before it that is the same
void Add(StyleSpans& spans, std::size_t end, std::uint32_t style) {
    if (end <= (spans.empty() ? 0 : spans.back().end)) return;
    if (!spans.empty() && spans.back().style == style) spans.back().end = end;
    else spans.push_back({end, style});
}

//@own: styles after others
void Append(StyleSpans& spans, const StyleSpans& more) {
    const std::size_t at = spans.empty() ? 0 : spans.back().end;
    for (const StyleSpan& span : more) Add(spans, at + span.end, span.style);
}

} // namespace

//@own: see the header
StyleSpans TextEditor::StylesOf(std::size_t from, std::size_t to) const {
    StyleSpans part;
    std::size_t begins = 0;
    for (const StyleSpan& span : styles_) {
        if (span.end > from && begins < to) Add(part, std::min(span.end, to) - from, span.style);
        begins = span.end;
    }
    return part;
}

//@own: see the header
void TextEditor::PutStyles(std::size_t from, std::size_t to, const StyleSpans& with) {
    StyleSpans made = StylesOf(0, from);
    Append(made, with), Append(made, StylesOf(to, text_.size()));
    styles_ = std::move(made);
}

//@own: see the header
void TextEditor::SetText(std::string text, StyleSpans styles) {
    if (composed_ != 0) return;
    if (text != text_) SetText(std::move(text)), styles_ = std::move(styles);
    else if (styles != styles_) {
        Record({0, text_, text_, anchor_, head_, styles_, styles, true});
        styles_ = std::move(styles);
        typing_ = false;
    }
}

//@own: see the header
std::uint32_t TextEditor::TypingStyle() const {
    if (typedStyle_) return *typedStyle_;
    if (styles_.empty()) return 0;
    std::size_t at = SelectionStart();
    if (!HasSelection() && at > 0 && (text_[at - 1] != '\n' || at == text_.size())) --at;
    const auto span = std::upper_bound(styles_.begin(), styles_.end(), at, [](std::size_t byte, const StyleSpan& s) { return byte < s.end; });
    return span == styles_.end() ? styles_.back().style : span->style;
}

//@own: see the header
void TextEditor::Restyle(const std::function<std::uint32_t(std::uint32_t)>& change) {
    if (composed_ != 0) return;
    if (!HasSelection()) {
        typedStyle_ = change(TypingStyle());
        return;
    }
    const std::size_t from = SelectionStart(), to = SelectionEnd();
    const StyleSpans before = StylesOf(from, to);
    StyleSpans after;
    for (const StyleSpan& span : before) Add(after, span.end, change(span.style));
    if (after == before) return;
    const std::string part = Selected();
    Record({from, part, part, anchor_, head_, before, after, true});
    PutStyles(from, to, after);
    typing_ = false;
}

//@own: a change of its own in the history, what was undone forgotten
void TextEditor::Record(Change change) {
    undo_.push_back(std::move(change));
    if (undo_.size() > kHistory) undo_.erase(undo_.begin());
    redo_.clear();
}

//@own: the caret at a byte index, the selection's other end kept when it extends
void TextEditor::PlaceCaret(std::size_t at, bool extend) {
    head_ = std::min(at, text_.size());
    if (!extend) anchor_ = head_;
    typing_ = false, typedStyle_.reset();
}

//@own: the word under a byte index, or the run of what is no word
void TextEditor::SelectWordAt(std::size_t at) {
    at = std::min(at, text_.size());
    if (text_.empty()) return;
    const bool word = WordByte(text_[at < text_.size() ? at : at - 1]);
    std::size_t from = at, to = at;
    while (from > 0 && WordByte(text_[from - 1]) == word && text_[from - 1] != '\n') --from;
    while (to < text_.size() && WordByte(text_[to]) == word && text_[to] != '\n') ++to;
    anchor_ = from, head_ = to;
    typing_ = false;
}

//@own: see the header
void TextEditor::SelectParagraphAt(std::size_t at) {
    at = std::min(at, text_.size());
    const std::size_t before = at == 0 ? std::string::npos : text_.rfind('\n', at - 1), after = text_.find('\n', at);
    anchor_ = before == std::string::npos ? 0 : before + 1, head_ = after == std::string::npos ? text_.size() : after + 1;
    typing_ = false;
}

//@own: a line without its breaks, or a text with one line feed for each
std::string TextEditor::Kept(const std::string& utf8) const {
    if (!multiline_) return OneLine(utf8);
    std::string out;
    for (std::size_t i = 0; i < utf8.size(); ++i) {
        const char c = utf8[i];
        if (c == '\r') {
            if (i + 1 == utf8.size() || utf8[i + 1] != '\n') out += '\n';
        } else if (static_cast<unsigned char>(c) >= 0x20 ? c != 0x7F : c == '\n' || c == '\t') {
            out += c;
        }
    }
    return out;
}

//@own: the whole line
void TextEditor::SelectAll() {
    anchor_ = 0, head_ = text_.size();
    typing_ = false;
}

//@own: the caret moved by a step; a selection that does not extend collapses to its end on that side, for a character
void TextEditor::Move(Step step, bool forward, bool extend) {
    std::size_t to = head_;
    if (HasSelection() && !extend && step == Step::Character) to = forward ? SelectionEnd() : SelectionStart();
    else if (step == Step::Character) to = forward ? NextCharacter(text_, head_) : PreviousCharacter(text_, head_);
    else if (step == Step::Word) to = forward ? NextWord(text_, head_) : PreviousWord(text_, head_);
    else if (forward) to = std::min(text_.find('\n', head_), text_.size());
    else to = head_ == 0 ? 0 : text_.rfind('\n', head_ - 1) + 1;   // none found is npos, whose next is 0
    PlaceCaret(to, extend);
}

// NSUndoTyping goes on while what is typed is at the end of what was typed so far, or what is taken away ends there; no time and no word ends it.
//@re D AppKit -[NSUndoTyping coalesceAffectedRange:replacementRange:selectedRange:text:]
void TextEditor::Replace(std::size_t from, std::size_t to, const std::string& with, const StyleSpans* styles) {
    const bool typed = from == to && !with.empty(), taken = from < to && with.empty();
    Change* const last = typing_ && !undo_.empty() && !HasSelection() ? &undo_.back() : nullptr;
    const std::size_t end = last ? last->at + last->come.size() : 0;
    const std::uint32_t style = TypingStyle();
    StyleSpans gone = StylesOf(from, to), come;
    if (styles) come = *styles;
    else Add(come, with.size(), style);
    PutStyles(from, to, come);
    if (last && typed && from == end) {
        last->come += with, Append(last->comeStyles, come);
        redo_.clear();
    } else if (last && taken && to == end) {
        // Past where the typing began, what was there before it.
        if (from < last->at) {
            StyleSpans before;
            for (const StyleSpan& span : gone) Add(before, std::min(span.end, last->at - from), span.style);
            Append(before, last->goneStyles);
            last->gone = text_.substr(from, last->at - from) + last->gone, last->at = from, last->goneStyles = std::move(before);
        }
        last->come.resize(from - last->at);
        StyleSpans kept;
        for (const StyleSpan& span : last->comeStyles) Add(kept, std::min(span.end, last->come.size()), span.style);
        last->comeStyles = std::move(kept);
        redo_.clear();
    } else {
        Record({from, text_.substr(from, to - from), with, anchor_, head_, std::move(gone), std::move(come)});
    }
    typing_ = true;
    text_.replace(from, to - from, with);
    anchor_ = head_ = from + with.size();
    // A text taken away whole leaves its style to what is typed next.
    if (text_.empty()) typedStyle_ = style;
    else typedStyle_.reset();
}

//@own: text in place of the selection
bool TextEditor::Insert(const std::string& utf8) {
    if (composed_ != 0 || !replaced_.empty()) Compose({}, 0);
    const std::string line = Kept(utf8);
    if (line.empty()) return false;
    Replace(SelectionStart(), SelectionEnd(), line);
    return true;
}

//@own: see the header; what is not kept of the text leaves the styles without their places
bool TextEditor::Insert(const std::string& utf8, const StyleSpans& styles) {
    if (Kept(utf8) != utf8 || styles.empty() || styles.back().end != utf8.size()) return Insert(utf8);
    if (composed_ != 0 || !replaced_.empty()) Compose({}, 0);
    Replace(SelectionStart(), SelectionEnd(), utf8, &styles);
    return true;
}

//@own: the selection, or a step from the caret, taken away
bool TextEditor::Delete(Step step, bool forward) {
    std::size_t from = SelectionStart(), to = SelectionEnd();
    if (from == to) {
        const std::size_t at = head_;
        const std::size_t other = step == Step::Character ? (forward ? NextCharacter(text_, at) : PreviousCharacter(text_, at))
                                  : step == Step::Word    ? (forward ? NextWord(text_, at) : PreviousWord(text_, at))
                                                          : (forward ? std::min(text_.find('\n', at), text_.size()) : at == 0 ? 0 : text_.rfind('\n', at - 1) + 1);
        from = std::min(at, other), to = std::max(at, other);
    }
    if (from == to) return false;
    Replace(from, to, {});
    return true;
}

//@own: the composition put in its own place, or the selection's at its start, the selection given back when it is dropped
void TextEditor::Compose(const std::string& utf8, std::size_t caret) {
    const std::string line = Kept(utf8);
    if (composed_ == 0) {
        if (line.empty() && replaced_.empty()) return;
        if (replaced_.empty()) {
            composedAt_ = SelectionStart(), replaced_ = Selected();
            const std::uint32_t style = TypingStyle();
            replacedStyles_ = StylesOf(composedAt_, composedAt_ + replaced_.size());
            PutStyles(composedAt_, composedAt_ + replaced_.size(), {});
            text_.erase(composedAt_, replaced_.size());
            typedStyle_ = style;
        }
    } else {
        PutStyles(composedAt_, composedAt_ + composed_, {});
        text_.erase(composedAt_, composed_);
    }
    composed_ = line.size();
    if (line.empty()) {
        PutStyles(composedAt_, composedAt_, replacedStyles_);
        text_.insert(composedAt_, replaced_);
        replacedStyles_.clear();
        anchor_ = composedAt_, head_ = composedAt_ + replaced_.size();
        replaced_.clear();
        return;
    }
    PutStyles(composedAt_, composedAt_, {{line.size(), TypingStyle()}});
    text_.insert(composedAt_, line);
    anchor_ = head_ = composedAt_ + std::min(caret, line.size());
}

//@own: where the composition is
std::optional<std::pair<std::size_t, std::size_t>> TextEditor::Composition() const {
    if (composed_ == 0) return std::nullopt;
    return std::pair{composedAt_, composedAt_ + composed_};
}

//@own: back to the state before the last change
bool TextEditor::Undo() {
    if (undo_.empty() || composed_ != 0) return false;
    Change change = std::move(undo_.back());
    undo_.pop_back();
    PutStyles(change.at, change.at + change.come.size(), change.goneStyles);
    text_.replace(change.at, change.come.size(), change.gone);
    anchor_ = change.anchor, head_ = change.head;
    redo_.push_back(std::move(change));
    typing_ = false, typedStyle_.reset();
    return true;
}

//@own: the change undone last made again
bool TextEditor::Redo() {
    if (redo_.empty() || composed_ != 0) return false;
    Change change = std::move(redo_.back());
    redo_.pop_back();
    PutStyles(change.at, change.at + change.gone.size(), change.comeStyles);
    text_.replace(change.at, change.gone.size(), change.come);
    if (change.restyles) anchor_ = change.anchor, head_ = change.head;
    else anchor_ = head_ = change.at + change.come.size();
    undo_.push_back(std::move(change));
    typing_ = false, typedStyle_.reset();
    return true;
}

} // namespace Glassier::Runtime
