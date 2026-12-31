#include "Text/Fold.h"

#include "Text/Utf8.h"

#include <cstddef>

namespace Glassier::Text {

namespace {

// U+00C0 to U+017F without their marks, small; a point is a letter that stays as it is.
constexpr std::string_view kBases =
    "aaaaaa.ceeeeiiii.nooooo..uuuuy..aaaaaa.ceeeeiiii.nooooo..uuuuy.y"
    "aaaaaaccccccccdd..eeeeeeeeeegggggggghh..iiiiiiiii...jjkk.llllll."
    "...nnnnnn...oooooo..rrrrrrsssssssstttt..uuuuuuuuuuuuwwyyyzzzzzz.";
static_assert(kBases.size() == 0x180 - 0xC0);

//@own: a capital's small letter in the Latin, Greek and Cyrillic blocks
char32_t Small(char32_t c) {
    const auto in = [&](char32_t from, char32_t to) { return c >= from && c <= to; };
    if (in(U'A', U'Z') || (in(0xC0, 0xDE) && c != 0xD7) || (in(0x391, 0x3A9) && c != 0x3A2) || in(0x410, 0x42F)) return c + 32;
    if (in(0x400, 0x40F)) return c + 80;
    if (in(0x100, 0x137) || in(0x14A, 0x177) || in(0x460, 0x481) || in(0x48A, 0x4BF)) return c | 1;
    if ((in(0x139, 0x148) || in(0x179, 0x17E)) && c % 2 == 1) return c + 1;
    return c;
}

} // namespace

//@own: see the header
std::u32string FoldedForSearch(std::string_view utf8) {
    std::u32string folded;
    for (std::size_t at = 0; at < utf8.size();) {
        char32_t c = NextCharacter(utf8, at);
        if (c >= 0x300 && c <= 0x36F) continue;   // a mark of its own
        if (c >= 0xC0 && c < 0x180 && kBases[c - 0xC0] != '.') c = static_cast<unsigned char>(kBases[c - 0xC0]);
        folded.push_back(Small(c));
    }
    return folded;
}

//@own: see the header
bool BeginsWithFolded(std::string_view text, const std::u32string& folded) { return !folded.empty() && FoldedForSearch(text).starts_with(folded); }

} // namespace Glassier::Text
