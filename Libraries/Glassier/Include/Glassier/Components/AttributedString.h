#pragma once

#include <Glassier/Components/Font.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// Foundation's AttributedString with SwiftUI's attributes: a text whose parts have looks of their own. Text shows one and TextEditor writes one.
//
//     AttributedString words("Read the ");
//     words += AttributedString("notes", {.font = Font::Body().Bold(), .link = "https://example.com"});
//     Text(words)
//
// A Text of one is broken, aligned and cut as any Text is, each line as high as what is in it. Its links open with a click.
//
// Open seams: AttributedParagraphs (a paragraph's own alignment, spacing and lists), AttributedAttachments (pictures in the text),
// AttributedTextShrinks (minimumScaleFactor leaves it as it is), AttributedBidi (parts of
// different looks stand one after another from left to right, though each is read in its own direction), AttributedLinks (a screen reader is told the
// whole text, not each link in it).
namespace Glassier::Components {

// What a part of a text says of itself; what it does not say is the text's around it.
struct TextAttributes {
    std::optional<Components::Font> font = {};
    std::optional<Color> foregroundColor = {}, backgroundColor = {};
    bool underline = false, strikethrough = false;
    std::string link = {};   // an address, which a click opens; the part is in the link's colour
    bool operator==(const TextAttributes&) const = default;
};

class AttributedString {
public:
    struct Run {
        std::size_t from = 0, to = 0;   // bytes of the text
        TextAttributes attributes;
        bool operator==(const Run&) const = default;
    };

    AttributedString() = default;
    AttributedString(std::string text, TextAttributes attributes = {});

    const std::string& String() const { return text_; }
    std::size_t Size() const { return text_.size(); }
    // One after another over the whole text, two beside each other never alike.
    const std::vector<Run>& Runs() const { return runs_; }
    // Those of the byte, or of the last one past the end.
    TextAttributes At(std::size_t byte) const;
    // A part with what `change` makes of the attributes of each run in it.
    void Change(std::size_t from, std::size_t to, const std::function<void(TextAttributes&)>& change);
    void Replace(std::size_t from, std::size_t to, const AttributedString& with);
    AttributedString Part(std::size_t from, std::size_t to) const;
    AttributedString& operator+=(const AttributedString& other);
    friend AttributedString operator+(AttributedString a, const AttributedString& b) { return a += b; }
    bool operator==(const AttributedString&) const = default;

private:
    void Add(std::size_t to, const TextAttributes& attributes);
    std::string text_;
    std::vector<Run> runs_;
};

// What is selected in an AttributedString being written, in bytes, and how what is typed next looks where nothing is and the program or the keys have
// said so (AttributedTextSelection): TextEditorOptions::selection keeps it, for a toolbar to read and to change the looks by.
struct AttributedTextSelection {
    std::size_t from = 0, to = 0;
    std::optional<TextAttributes> typing = {};
    bool operator==(const AttributedTextSelection&) const = default;
    // Those of the selection's first character; without a selection, those of what is typed next.
    TextAttributes TypingAttributes(const AttributedString& text) const;
    // transformAttributes(in:): those of what is selected changed, else those of what is typed next.
    void Transform(AttributedString& text, const std::function<void(TextAttributes&)>& change);
};

// The looks a Format menu turns on and off. A part without a font of its own has `font`.
enum class TextTrait : std::uint8_t { Bold, Italic, Underline, Strikethrough };
bool HasTrait(const TextAttributes& attributes, TextTrait trait, const Font& font = Components::Font::Body());
void SetTrait(TextAttributes& attributes, TextTrait trait, bool on, const Font& font = Components::Font::Body());

Runtime::Element Text(AttributedString text);

} // namespace Glassier::Components
