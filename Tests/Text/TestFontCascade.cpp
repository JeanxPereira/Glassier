#include "../../Libraries/Glassier/Text/HvglGlyph.h"

#include <Glassier/Components/Paragraph.h>
#include <Glassier/Text/FontCascade.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

using namespace Glassier;
using namespace Glassier::Text;

namespace {

template <class T>
void Put(std::vector<std::uint8_t>& bytes, T value) {
    const auto* const from = reinterpret_cast<const std::uint8_t*>(&value);
    bytes.insert(bytes.end(), from, from + sizeof(T));
}

// A square of two axes' part and a composite that holds it moved: glyph 0 the composite, part 1 the square.
std::vector<std::uint8_t> Table() {
    std::vector<std::uint8_t> square;
    for (const int v : {0, 1, 1, 4}) Put(square, static_cast<std::uint16_t>(v));
    Put(square, std::uint16_t{4});
    for (int i = 0; i < 4; ++i) Put(square, std::uint8_t{0});   // a curve's points: halfway between the two off it
    while (square.size() % 8 != 0) Put(square, std::uint8_t{0});
    const double corners[4][2] = {{0, 0}, {100, 0}, {100, 100}, {0, 100}};
    for (const auto& corner : corners)
        for (const double v : {0.5, 0.0, corner[0], corner[1]}) Put(square, v);
    for (int i = 0; i < 16; ++i) Put(square, 0.0);                                   // below the default
    for (int i = 0; i < 4; ++i)
        for (const double v : {0.0, 0.0, corners[i][0], 0.0}) Put(square, v);        // above it: twice as wide

    std::vector<std::uint8_t> composite;
    const std::uint16_t header[18] = {1, 1, 1, 2, 2, 1, 0, 1, 1, 0, 0, 0, 9, 11, 13, 13, 14, 17};
    for (const std::uint16_t v : header) Put(composite, v);
    Put(composite, std::uint32_t{1}), Put(composite, std::uint16_t{0}), Put(composite, std::uint16_t{0});
    for (const int v : {0, 0, 1, 0}) Put(composite, static_cast<std::uint16_t>(v));   // one extreme above the default, on row 0
    Put(composite, 0.5f);
    Put(composite, 10.0f), Put(composite, 20.0f), Put(composite, std::uint16_t{0}), Put(composite, std::uint16_t{0});

    std::vector<std::uint8_t> table;
    Put(table, std::uint16_t{3}), Put(table, std::uint16_t{1}), Put(table, std::uint32_t{0}), Put(table, std::uint32_t{2}), Put(table, std::uint32_t{24}), Put(table, std::uint32_t{1}), Put(table, std::uint32_t{0});
    Put(table, std::uint32_t{12}), Put(table, static_cast<std::uint32_t>(12 + composite.size())), Put(table, static_cast<std::uint32_t>(12 + composite.size() + square.size()));
    table.insert(table.end(), composite.begin(), composite.end()), table.insert(table.end(), square.begin(), square.end());
    return table;
}

} // namespace

TEST_CASE("HvglGlyph: a part's axis is moved by the glyph's, and the part by its place") {
    const std::vector<std::uint8_t> table = Table();
    const float half[] = {0.0f}, whole[] = {1.0f};
    const GlyphPath rest = HvglGlyphPath(table, 0, half, 1.0, {});
    REQUIRE(rest.size() == 6);
    CHECK(rest[1].kind == GlyphSegment::Kind::Quad);
    CHECK(rest[2].points[0].x == doctest::Approx(110.0));
    CHECK(rest[2].points[0].y == doctest::Approx(20.0));
    CHECK(rest[2].points[1].x == doctest::Approx(110.0));
    CHECK(rest[2].points[1].y == doctest::Approx(70.0));
    // At the glyph's whole axis the part is at half of its own: half as wide again.
    const GlyphPath wide = HvglGlyphPath(table, 0, whole, 1.0, {});
    REQUIRE(wide.size() == 6);
    CHECK(wide[2].points[0].x == doctest::Approx(160.0));
    CHECK(wide[2].points[1].y == doctest::Approx(70.0));
    // Cut short, it draws nothing.
    CHECK(HvglGlyphPath(std::span(table).first(table.size() - 40), 0, half, 1.0, {}).empty());
    CHECK(HvglGlyphPath(table, 1, half, 1.0, {}).empty());
}

TEST_CASE("FontCascade: the person's languages come before the system's order") {
    const std::vector<CascadeFont> plain = CascadeOrder({"pt-BR", "en"}), japanese = CascadeOrder({"ja-JP", "zh-Hant-TW", "en"});
    CHECK(plain.front() == CascadeFont::SimplifiedChinese);
    CHECK(japanese[0] == CascadeFont::Japanese);
    CHECK(japanese[1] == CascadeFont::TraditionalChinese);
    CHECK(japanese[2] == CascadeFont::SimplifiedChinese);
    CHECK(japanese.size() == plain.size());
    CHECK(CascadeOrder({"zh-Hant-HK"}).front() == CascadeFont::HongKongChinese);
    CHECK(CascadeFontName(CascadeFont::Japanese, WeightClassOf(510.0)) == ".HiraKakuInterface-W5");
    CHECK(CascadeFontName(CascadeFont::SimplifiedChinese, WeightClassOf(1000.0)) == ".PingFangUITextSC-Heavy");
    CHECK(TallnessOf("vi-VN") == 2);
    CHECK(TallnessOf("hi") == 3);
    CHECK(TallnessOf("he") == 0);
}

TEST_CASE("LineBreaks: spaces, and between the characters of the scripts without them") {
    using Components::LineBreaks;
    CHECK(LineBreaks("one two") == std::vector<std::size_t>{3});
    // No line begins with a full stop.
    CHECK(LineBreaks("\u8bbe\u7f6e\u3002\u597d") == std::vector<std::size_t>{3, 9});
    CHECK(LineBreaks("\uc571 \uc2a4\ud1a0\uc5b4") == std::vector<std::size_t>{3});
    // Thai's by its dictionary: "language" and "Thai".
    CHECK(LineBreaks("\u0e20\u0e32\u0e29\u0e32\u0e44\u0e17\u0e22") == std::vector<std::size_t>{12});
}
