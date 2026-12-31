#include "AccessibleText.h"

#include <algorithm>

namespace Glassier::Platform {

namespace {

//@own: whether a byte goes on with the character before it
bool Continues(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

//@own: the letters, the digits and everything past ASCII, which a word is made of (Runtime/TextEditor.h)
bool OfWord(char c) {
    const auto b = static_cast<unsigned char>(c);
    return b >= 0x80 || (b >= '0' && b <= '9') || (b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') || b == '_';
}

//@own: whether a piece of a unit begins at a byte past the first
bool Begins(const std::string& s, std::size_t at, TextUnit unit) {
    if (Continues(s[at])) return false;
    const char before = s[at - 1];
    switch (unit) {
    case TextUnit::Character: return true;
    case TextUnit::Word: return OfWord(s[at]) && !OfWord(before);
    case TextUnit::Line: return before == '\n';
    case TextUnit::Sentence: break;
    }
    if (before == '\n') return true;
    if (before != ' ' || s[at] == ' ') return false;
    const std::size_t end = s.find_last_not_of(' ', at - 1);
    return end != std::string::npos && (s[end] == '.' || s[end] == '!' || s[end] == '?');
}

} // namespace

//@own: see the header
int CharacterCount(const std::string& s) { return static_cast<int>(std::ranges::count_if(s, [](char c) { return !Continues(c); })); }

//@own: see the header
int CharacterOfByte(const std::string& s, std::size_t byte) { return CharacterCount(s.substr(0, byte)); }

//@own: see the header
std::size_t ByteOfCharacter(const std::string& s, int character) {
    std::size_t at = 0;
    for (; at < s.size() && character > 0; --character)
        do ++at;
        while (at < s.size() && Continues(s[at]));
    return at;
}

//@own: see the header
std::uint32_t CharacterAt(const std::string& s, int character) {
    std::size_t at = ByteOfCharacter(s, character);
    if (at >= s.size()) return 0;
    const auto first = static_cast<unsigned char>(s[at]);
    std::uint32_t c = first < 0x80 ? first : first < 0xE0 ? first & 0x1Fu : first < 0xF0 ? first & 0x0Fu : first & 0x07u;
    while (++at < s.size() && Continues(s[at])) c = (c << 6) | (static_cast<unsigned char>(s[at]) & 0x3Fu);
    return c;
}

//@own: see the header
std::string CharactersOf(const std::string& s, int from, int to) {
    const std::size_t begin = ByteOfCharacter(s, from), end = to < 0 ? s.size() : ByteOfCharacter(s, to);
    return end > begin ? s.substr(begin, end - begin) : std::string();
}

//@own: the piece a character is in; at the end of the text the last one, or an empty line after a line break
TextPiece PieceAt(const std::string& s, int character, TextUnit unit) {
    const std::size_t at = ByteOfCharacter(s, character);
    if (at >= s.size() && (s.empty() || unit == TextUnit::Character || (unit == TextUnit::Line && s.back() == '\n'))) return {CharacterCount(s), CharacterCount(s), {}};
    std::size_t begin = std::min(at, s.size() - 1), end = begin + 1;
    while (begin > 0 && !Begins(s, begin, unit)) --begin;
    while (end < s.size() && !Begins(s, end, unit)) ++end;
    return {CharacterOfByte(s, begin), CharacterOfByte(s, end), s.substr(begin, end - begin)};
}

//@own: what the two texts have in common at their start and at their end left out
std::optional<TextChange> ChangeBetween(const std::string& before, const std::string& now) {
    if (before == now) return std::nullopt;
    const std::size_t least = std::min(before.size(), now.size());
    std::size_t start = 0, end = 0;
    while (start < least && before[start] == now[start]) ++start;
    while (start > 0 && ((start < before.size() && Continues(before[start])) || (start < now.size() && Continues(now[start])))) --start;
    while (end < least - start && before[before.size() - 1 - end] == now[now.size() - 1 - end]) ++end;
    while (end > 0 && Continues(before[before.size() - end])) --end;
    return TextChange{CharacterOfByte(before, start), before.substr(start, before.size() - end - start), now.substr(start, now.size() - end - start)};
}

} // namespace Glassier::Platform
