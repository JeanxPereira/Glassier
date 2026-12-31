#pragma once

// A text as a screen reader asks for it: by characters, which are code points here, where Glassier's texts go by the bytes of UTF-8.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

namespace Glassier::Platform {

int CharacterCount(const std::string& utf8);
// The character that begins at a byte, and the byte where a character begins; past the end, the end.
int CharacterOfByte(const std::string& utf8, std::size_t byte);
std::size_t ByteOfCharacter(const std::string& utf8, int character);
// The code point there; 0 at the end.
std::uint32_t CharacterAt(const std::string& utf8, int character);
// The characters from one to another; -1 is the end.
std::string CharactersOf(const std::string& utf8, int from, int to);

// A line is a paragraph: where the lines on the screen break is not told. A piece goes on to the start of the next one.
enum class TextUnit : std::uint8_t { Character, Word, Sentence, Line };
struct TextPiece {
    int from = 0, to = 0;
    std::string text;
};
TextPiece PieceAt(const std::string& utf8, int character, TextUnit unit);

// What was taken from a text and what was put in its place, at a character; none between the same texts.
struct TextChange {
    int at = 0;
    std::string gone, come;
};
std::optional<TextChange> ChangeBetween(const std::string& before, const std::string& now);

} // namespace Glassier::Platform
