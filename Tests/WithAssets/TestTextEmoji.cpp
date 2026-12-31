#include <Glassier/Text/Emoji.h>
#include <Glassier/Text/FontFace.h>
#include <Glassier/Text/Rasterizer.h>
#include <Glassier/Text/Shaper.h>
#include <Glassier/Text/SystemFont.h>

#include <doctest/doctest.h>

#include <string>

#include "../AppleResources.h"

using namespace Glassier;
using namespace Glassier::Text;

namespace {

struct Line { std::unique_ptr<FontFace> face; ShapedLine line; double advance = 0.0; };

Line At(const std::string& text, double pointSize) {
    Line made{FontFace::Load(AssetFile(Asset::SystemFont({}))), {}};
    REQUIRE(made.face != nullptr);
    SystemFontDescription description = MakeBodyDescription();
    description.pointSize = pointSize;
    REQUIRE(ApplyDescription(description, *made.face));
    ShapeOptions options;
    options.pointSize = pointSize;
    made.line = Shape(*made.face, text, options), made.advance = made.line.TotalAdvance() * pointSize / made.face->UnitsPerEm();
    return made;
}

} // namespace

TEST_CASE("Emoji: one glyph each, as wide as CoreText's advances and drawn in its colours") {
    const std::filesystem::path font = AssetFile(Asset::EmojiFont({}));
    if (font.empty()) {
        MESSAGE("NOT VERIFIED: the assets hold no Apple Color Emoji.ttc");
        return;
    }
    REQUIRE(UseEmoji(font));
    for (const char* const one : {"\xE2\x9C\x85", "1\xEF\xB8\x8F\xE2\x83\xA3", "\xF0\x9F\x87\xA7\xF0\x9F\x87\xB7", "\xF0\x9F\x91\x8B\xF0\x9F\x8F\xBD", "\xF0\x9F\x91\xA9\xE2\x80\x8D\xF0\x9F\x92\xBB"}) {
        CAPTURE(one);
        const Line made = At(one, 13.0);
        int wide = 0;
        for (const ShapedGlyph& glyph : made.line.glyphs) {
            wide += glyph.advance > 0.0;
            CHECK(glyph.emoji);
        }
        CHECK(wide == 1);
        // round(16.25 / 800 * (800 + 116)): the effective size and the font's track at 13 points.
        CHECK(made.advance == doctest::Approx(19.0));
    }
    const Line made = At("\xE2\x9C\x85", 13.0);
    RasterOptions options;
    options.pointSize = 13.0, options.scale = 2.0;
    const LineImage drawn = RasterizeLine(*made.face, made.line, options);
    int left = drawn.image.width, right = -1, top = drawn.image.height, bottom = -1, green = 0;
    for (int y = 0; y < drawn.image.height; ++y)
        for (int x = 0; x < drawn.image.width; ++x)
            if (const float* const p = drawn.image.Pixel(x, y); p[3] > 0.0f) left = std::min(left, x), right = std::max(right, x), top = std::min(top, y), bottom = std::max(bottom, y), green += p[1] > p[0] + 0.2f && p[1] > p[2] + 0.2f;
    CHECK(green > 200);
    CHECK(right - left < 33);
    CHECK(bottom - top < 33);
    // 3.25 points under the baseline, at most.
    CHECK(bottom < drawn.origin.y + 7);
    UseEmoji({});
    CHECK_FALSE(At("\xE2\x9C\x85", 13.0).line.glyphs.front().emoji);
}
