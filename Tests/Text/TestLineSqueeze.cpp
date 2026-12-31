#include <Glassier/Text/Shaper.h>

#include <doctest/doctest.h>

#include <string_view>
#include <vector>

using namespace Glassier::Text;

namespace {

// Ten units a character.
ShapedLine Tens(std::string_view text) {
    ShapedLine line;
    for (std::size_t i = 0; i < text.size(); ++i) line.glyphs.push_back({static_cast<std::uint32_t>(text[i]), static_cast<std::uint32_t>(i), 10.0, 0.0, 0.0});
    return line;
}

std::vector<double> Advances(const ShapedLine& line) {
    std::vector<double> advances;
    for (const ShapedGlyph& glyph : line.glyphs) advances.push_back(glyph.advance);
    return advances;
}

} // namespace

TEST_CASE("LineSqueeze: every glyph but the last closes up, and what is around a space gives way on its far sides") {
    ShapedLine word = Tens("abc");
    SquishLine(word, "abc", -2.0);
    CHECK(Advances(word) == std::vector<double>{8.0, 8.0, 10.0});
    ShapedLine words = Tens("abc de");
    SquishLine(words, "abc de", -2.0);
    CHECK(Advances(words) == std::vector<double>{8.0, 7.0, 10.0, 7.0, 8.0, 10.0});
    CHECK(words.TotalAdvance() == 60.0 - 5 * 2.0);
}

TEST_CASE("LineSqueeze: a line cut at its end keeps what leaves room for the ellipsis, without a space before it") {
    const ShapedLine token = Tens(".");
    CHECK(TruncateLine(Tens("abcd"), "abcd", token, 40.0, 0.0).glyphs.size() == 4);
    CHECK(TruncateLine(Tens("abcd"), "abcd", token, 39.0, 0.0).TotalAdvance() == 30.0);
    CHECK(TruncateLine(Tens("ab cd"), "ab cd", token, 40.0, 0.0).TotalAdvance() == 30.0);
    // No room for the ellipsis: the whole line stays.
    CHECK(TruncateLine(Tens("abcd"), "abcd", token, 9.0, 0.0).glyphs.size() == 4);
}
