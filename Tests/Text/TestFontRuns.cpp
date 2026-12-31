#include <Glassier/Text/Emoji.h>

#include <doctest/doctest.h>

#include <string_view>
#include <vector>

using namespace Glassier::Text;

namespace {

// A text font with Latin letters, digits, (c) and the black heart suit; an emoji font with those two, digits and what is past U+2600.
bool InText(char32_t c) { return c < 0x250 || c == 0x2665; }
bool InEmoji(char32_t c) { return (c >= '0' && c <= '9') || c == 0xA9 || c == 0x20E3 || (c >= 0x2600 && c != 0xFFFD); }

std::vector<FontRun> Runs(std::string_view text) { return FontRuns(text, InText, InEmoji); }
bool WholeEmoji(std::string_view text) { return Runs(text) == std::vector<FontRun>{{0, text.size(), true}}; }
bool WholeText(std::string_view text) { return Runs(text) == std::vector<FontRun>{{0, text.size(), false}}; }

} // namespace

TEST_CASE("FontRuns: a line is parted where the font has no glyph and the emoji font has") {
    CHECK(Runs("").empty());
    CHECK(WholeText("plain 123"));
    CHECK(Runs("a \xE2\x9C\x85 b") == std::vector<FontRun>{{0, 2, false}, {2, 5, true}, {5, 7, false}});
    CHECK(WholeText("\xC3\xA7\xC3\xA3o"));
    // What neither has is the font's to show as missing; so is a byte out of place.
    CHECK(WholeText("\xCE\xB1"));
    CHECK(WholeText("a\xF0\x9F"));
}

TEST_CASE("FontRuns: an emoji of several characters is one") {
    CHECK(WholeEmoji("\xF0\x9F\x87\xA7\xF0\x9F\x87\xB7"));                                             // a flag
    CHECK(WholeEmoji("\xF0\x9F\x91\x8B\xF0\x9F\x8F\xBD"));                                             // a skin tone
    CHECK(WholeEmoji("\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x92\xBB"));                                 // joined
    CHECK(WholeEmoji("1\xEF\xB8\x8F\xE2\x83\xA3"));                                                     // a keycap
    CHECK(Runs("1 1\xE2\x83\xA3") == std::vector<FontRun>{{0, 2, false}, {2, 6, true}});
}

TEST_CASE("FontRuns: a character both have is the font's unless the emoji is asked for") {
    CHECK(WholeText("\xC2\xA9"));
    CHECK(WholeEmoji("\xC2\xA9\xEF\xB8\x8F"));
    CHECK(WholeText("\xE2\x99\xA5\xEF\xB8\x8E"));
    CHECK(WholeText("1\xEF\xB8\x8F"));   // a digit is an emoji only in its keycap
}
