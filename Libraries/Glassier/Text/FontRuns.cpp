#include <Glassier/Text/Emoji.h>

#include <algorithm>

namespace Glassier::Text {

namespace {

constexpr char32_t kTextStyle = 0xFE0E, kEmojiStyle = 0xFE0F, kJoiner = 0x200D, kKeycap = 0x20E3;

struct Character { char32_t code = 0; std::size_t size = 1; };

//@own: the character that begins at a byte of UTF-8; a byte out of place is one by itself
Character At(std::string_view text, std::size_t at) {
    const auto byte = [&](std::size_t i) { return static_cast<unsigned char>(text[i]); };
    const unsigned char lead = byte(at);
    const std::size_t size = lead < 0x80 ? 1 : lead >= 0xF0 && lead < 0xF8 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
    if (size == 1) return {lead < 0x80 ? char32_t{lead} : char32_t{0xFFFD}, 1};
    if (lead >= 0xF8 || at + size > text.size()) return {0xFFFD, 1};
    char32_t code = lead & (0xFFu >> (size + 1));
    for (std::size_t i = 1; i < size; ++i) {
        if ((byte(at + i) & 0xC0) != 0x80) return {0xFFFD, 1};
        code = (code << 6) | (byte(at + i) & 0x3Fu);
    }
    return {code, size};
}

//@own: one half of a flag
bool Regional(char32_t c) { return c >= 0x1F1E6 && c <= 0x1F1FF; }
//@own: a skin tone
bool Tone(char32_t c) { return c >= 0x1F3FB && c <= 0x1F3FF; }
//@own: a letter of the name a flag of a region carries
bool FlagTag(char32_t c) { return c >= 0xE0020 && c <= 0xE007F; }

} // namespace

//@own: UTS 51's sequences, each whole in the font that has all of it; which of two fonts a character has two glyphs in is CTEmojiPolicy's, read only as far as U+FE0F
std::vector<FontRun> FontRuns(std::string_view utf8, const std::function<bool(char32_t)>& font, const std::function<bool(char32_t)>& emoji) {
    std::vector<FontRun> runs;
    const auto add = [&](std::size_t from, std::size_t to, bool other) {
        if (!runs.empty() && runs.back().emoji == other) runs.back().to = to;
        else runs.push_back({from, to, other});
    };
    if (std::ranges::all_of(utf8, [](char c) { return static_cast<unsigned char>(c) < 0x80; })) {
        if (!utf8.empty()) add(0, utf8.size(), false);
        return runs;
    }
    for (std::size_t from = 0; from < utf8.size();) {
        const Character first = At(utf8, from);
        std::size_t to = from + first.size;
        bool ours = font(first.code), theirs = emoji(first.code), asks = false, refuses = false, keycap = false;
        const auto take = [&](const Character& next) {
            ours = ours && font(next.code), theirs = theirs && emoji(next.code), to += next.size;
        };
        if (theirs && Regional(first.code) && to < utf8.size())
            if (const Character next = At(utf8, to); Regional(next.code)) take(next);
        while (theirs && to < utf8.size()) {
            const Character next = At(utf8, to);
            if (next.code == kEmojiStyle) asks = true, to += next.size;
            else if (next.code == kTextStyle) refuses = true, to += next.size;
            else if (next.code == kKeycap && first.code < 0x80) keycap = true, take(next);
            else if (Tone(next.code) && first.code >= 0x80) take(next);
            else if (FlagTag(next.code) && first.code >= 0x80) to += next.size;
            else if (next.code == kJoiner && first.code >= 0x80 && to + next.size < utf8.size()) {
                const Character joined = At(utf8, to + next.size);
                if (joined.code < 0x80 || !emoji(joined.code)) break;
                to += next.size, take(joined);
            } else break;
        }
        // The emoji font's digits are only the parts its keycaps are made of.
        const bool whole = theirs && (first.code >= 0x80 || keycap);
        add(from, to, whole && (!ours || (asks && !refuses))), from = to;
    }
    return runs;
}

} // namespace Glassier::Text
