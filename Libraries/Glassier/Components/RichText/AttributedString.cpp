#include <Glassier/Components/AttributedString.h>

#include <algorithm>
#include <utility>

namespace Glassier::Components {

//@own: a text of one run
AttributedString::AttributedString(std::string text, TextAttributes attributes) : text_(std::move(text)) {
    if (!text_.empty()) runs_.push_back({0, text_.size(), std::move(attributes)});
}

//@own: a run to a byte, joined with one before it that is alike
void AttributedString::Add(std::size_t to, const TextAttributes& attributes) {
    const std::size_t from = runs_.empty() ? 0 : runs_.back().to;
    if (to <= from) return;
    if (!runs_.empty() && runs_.back().attributes == attributes) runs_.back().to = to;
    else runs_.push_back({from, to, attributes});
}

//@own: see the header
TextAttributes AttributedString::At(std::size_t byte) const {
    if (runs_.empty()) return {};
    const auto run = std::ranges::upper_bound(runs_, byte, {}, &Run::to);
    return (run == runs_.end() ? runs_.back() : *run).attributes;
}

//@own: the runs cut at the part's ends and those within changed
void AttributedString::Change(std::size_t from, std::size_t to, const std::function<void(TextAttributes&)>& change) {
    to = std::min(to, text_.size());
    if (from >= to) return;
    const std::vector<Run> before = std::exchange(runs_, {});
    for (const Run& run : before) {
        const std::size_t a = std::clamp(from, run.from, run.to), b = std::clamp(to, run.from, run.to);
        Add(a, run.attributes);
        if (a < b) {
            TextAttributes changed = run.attributes;
            change(changed);
            Add(b, changed);
        }
        Add(run.to, run.attributes);
    }
}

//@own: see the header
AttributedString AttributedString::Part(std::size_t from, std::size_t to) const {
    AttributedString part;
    to = std::min(to, text_.size());
    if (from >= to) return part;
    part.text_ = text_.substr(from, to - from);
    for (const Run& run : runs_)
        if (run.to > from && run.from < to) part.Add(std::min(run.to, to) - from, run.attributes);
    return part;
}

//@own: what is before the part, the other text, and what is after it
void AttributedString::Replace(std::size_t from, std::size_t to, const AttributedString& with) {
    from = std::min(from, text_.size()), to = std::clamp(to, from, text_.size());
    AttributedString made = Part(0, from);
    made += with, made += Part(to, text_.size());
    *this = std::move(made);
}

//@own: one after the other
AttributedString& AttributedString::operator+=(const AttributedString& other) {
    const std::vector<Run> runs = other.runs_;   // which may be this one's own
    const std::size_t at = text_.size();
    text_ += other.text_;
    for (const Run& run : runs) Add(at + run.to, run.attributes);
    return *this;
}

//@re D SwiftUI AttributedTextSelection.typingAttributes(in:)
TextAttributes AttributedTextSelection::TypingAttributes(const AttributedString& text) const {
    if (from == to && typing) return *typing;
    const std::string& bytes = text.String();
    const std::size_t at = std::min(from, bytes.size());
    // In a paragraph's first place, those of what is after it.
    return text.At(from == to && at > 0 && (bytes[at - 1] != '\n' || at == bytes.size()) ? at - 1 : at);
}

//@re D SwiftUI AttributedString.transformAttributes(in:body:)
void AttributedTextSelection::Transform(AttributedString& text, const std::function<void(TextAttributes&)>& change) {
    if (from != to) return text.Change(from, to, change);
    TextAttributes next = TypingAttributes(text);
    change(next);
    typing = std::move(next);
}

//@own: see the header
bool HasTrait(const TextAttributes& attributes, TextTrait trait, const Font& font) {
    const Text::TextFace face = attributes.font.value_or(font).face;
    switch (trait) {
    case TextTrait::Bold: return face.weight >= FontWeight::Semibold;
    case TextTrait::Italic: return face.italic;
    case TextTrait::Underline: return attributes.underline;
    case TextTrait::Strikethrough: return attributes.strikethrough;
    }
    return false;
}

//@own: a font that comes to be the one around the text is not said
void SetTrait(TextAttributes& attributes, TextTrait trait, bool on, const Font& font) {
    if (HasTrait(attributes, trait, font) == on) return;
    if (trait == TextTrait::Underline) attributes.underline = on;
    else if (trait == TextTrait::Strikethrough) attributes.strikethrough = on;
    else {
        Font changed = attributes.font.value_or(font);
        if (trait == TextTrait::Italic) changed.face.italic = on;
        else changed = on ? changed.Bold() : changed.Weight(HasTrait({}, TextTrait::Bold, font) ? FontWeight::Regular : font.face.weight);
        attributes.font = changed == font ? std::nullopt : std::optional(changed);
    }
}

} // namespace Glassier::Components
