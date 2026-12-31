// Needs Assets/System/Library/Fonts/SFNS.ttf (GlassierTextAssetTests' main prints NOT VERIFIED and exits 2 without it).
#include <Glassier/Text/FontFace.h>
#include <Glassier/Text/Rasterizer.h>
#include <Glassier/Text/Shaper.h>
#include <Glassier/Text/SystemFont.h>
#include <Glassier/Window/Title.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include "../AppleResources.h"

using namespace Glassier;
using namespace Glassier::Window;

namespace {

std::filesystem::path TitleFontPath() {
    return AssetFile(Glassier::Asset::SystemFont({}));
}

std::unique_ptr<TitleRenderer> MakeRenderer() {
    std::string error;
    std::unique_ptr<TitleRenderer> renderer = TitleRenderer::Create(TitleFontPath(), &error);
    REQUIRE_MESSAGE(renderer != nullptr, error);
    return renderer;
}

struct Box {
    int minX = 1 << 30, minY = 1 << 30, maxX = -1, maxY = -1;
    bool Empty() const { return maxX < 0; }
};

// The body's pixels the line's visible part has ink on.
Box InkOf(const TitleRenderer::Line& line) {
    Box box;
    for (int y = 0; y < line.visibleHeight; ++y) {
        for (int x = 0; x < line.visibleWidth; ++x) {
            if (line.image->Pixel(x, y)[3] == 0.0f) continue;
            box.minX = std::min(box.minX, line.x + x);
            box.minY = std::min(box.minY, line.y + y);
            box.maxX = std::max(box.maxX, line.x + x);
            box.maxY = std::max(box.maxY, line.y + y);
        }
    }
    return box;
}

int WidthPx(double points, double scale) { return static_cast<int>(std::lround(points * scale)); }

// Where a glyph's ink starts, relative to its origin, in pixels at `scale`: rasterized alone at
// subpixel offset 0 from the same face and description (the bearing comes from the font outline).
double LeftBearingPx(const std::string& firstGlyph, double scale) {
    std::unique_ptr<Text::FontFace> face = Text::FontFace::Load(TitleFontPath());
    REQUIRE(face != nullptr);
    const Text::SystemFontDescription description = Text::MakeTitleDescription();
    REQUIRE(Text::ApplyDescription(description, *face));
    const std::vector<Text::Feature> features = Text::TitleFeatures();
    Text::ShapeOptions shape;
    shape.features = features;
    shape.trackingUnits = description.trackingUnits;
    const Text::ShapedLine line = Text::Shape(*face, firstGlyph, shape);
    Text::RasterOptions options;
    options.pointSize = description.pointSize;
    options.scale = scale;
    const Text::LineImage raster = Text::RasterizeLine(*face, line, options);
    int left = raster.image.width;
    for (int y = 0; y < raster.image.height; ++y) {
        for (int x = 0; x < raster.image.width; ++x) {
            if (raster.image.Pixel(x, y)[3] > 0.0f) left = std::min(left, x);
        }
    }
    return left - raster.origin.x;
}

} // namespace

// The title's ink lies vertically around the baseline (no higher than baseline - ascent, no lower than baseline +
// descent, hhea scaled to 13 pt), and its left edge is within 2 px of x = 84 * scale (the field at
// 82 and the cell's 2.0 inset, Notes/AppKit/TitleBar.md "Title text inset") plus the first glyph's
// left bearing.
TEST_CASE("title: the ink of 'Glassier' sits around the baseline and starts at x = 84 plus the bearing") {
    std::unique_ptr<TitleRenderer> renderer = MakeRenderer();
    const Text::SystemFontDescription description = Text::MakeTitleDescription();
    std::unique_ptr<Text::FontFace> metricsFace = Text::FontFace::Load(TitleFontPath());
    REQUIRE(metricsFace != nullptr);
    const Text::LineMetrics metrics = Text::MakeLineMetrics(description, *metricsFace);
    for (const double scale : {1.0, 2.0}) {
        for (const Appearance appearance : {Appearance::Light, Appearance::Dark}) {
            for (const ActiveState state : {ActiveState::Active, ActiveState::Inactive}) {
                const int widthPx = WidthPx(480.0, scale), heightPx = WidthPx(300.0, scale);
                const Box ink = InkOf(renderer->LineOf(widthPx, heightPx, scale, "Glassier", appearance, state));
                REQUIRE_FALSE(ink.Empty());
                const double baselinePx = 21.0 * scale;
                CHECK(ink.minY >= std::floor(baselinePx - metrics.ascent * scale));
                CHECK(ink.maxY + 1 <= std::ceil(baselinePx + metrics.descent * scale));
                const double expectedLeft = 84.0 * scale + LeftBearingPx("G", scale);
                CHECK(std::fabs(ink.minX - expectedLeft) <= 2.0);
            }
        }
    }
}

// The ink stays inside the title rect: 16.0 high from 8.0 below the top, from x = 82.0.
TEST_CASE("title: the ink is inside the title rect") {
    std::unique_ptr<TitleRenderer> renderer = MakeRenderer();
    for (const double scale : {1.0, 2.0}) {
        const Box ink = InkOf(renderer->LineOf(WidthPx(480.0, scale), WidthPx(300.0, scale), scale, "Glassier", Appearance::Dark, ActiveState::Active));
        const TitleLayout layout = renderer->Layout({480.0, 300.0}, "Glassier");
        REQUIRE_FALSE(ink.Empty());
        CHECK(ink.minX >= layout.rect.x * scale);
        CHECK(ink.minY >= layout.rect.y * scale);
        CHECK(ink.maxY + 1 <= (layout.rect.y + layout.rect.height) * scale);
        CHECK(ink.maxX + 1 <= std::floor(layout.clipRight * scale));
    }
}

// A narrow window clips a long string at the container width minus 10.0 and paints nothing
// right of it; the text reaches the limit (clipped, not ellipsized).
TEST_CASE("title: a long string is clipped at the container width minus 10") {
    std::unique_ptr<TitleRenderer> renderer = MakeRenderer();
    const std::string longTitle = "A very long window title that cannot fit in a narrow window at all";
    for (const double scale : {1.0, 2.0}) {
        const int widthPx = WidthPx(161.0, scale), heightPx = WidthPx(161.0, scale);
        const Box changed = InkOf(renderer->LineOf(widthPx, heightPx, scale, longTitle, Appearance::Light, ActiveState::Active));
        const int limit = static_cast<int>(std::floor((161.0 - 10.0) * scale));
        REQUIRE_FALSE(changed.Empty());
        CHECK(changed.maxX < limit);
        // The last column before the limit carries ink within a glyph width of the limit.
        CHECK(changed.maxX >= limit - static_cast<int>(8.0 * scale));
        CHECK(renderer->Layout({161.0, 161.0}, longTitle).clipRight == 151.0);
    }
}

TEST_CASE("title: a resize re-clips the line and rasterizes nothing") {
    std::unique_ptr<TitleRenderer> renderer = MakeRenderer();
    const auto line = [&](int width, ActiveState state) { return renderer->LineOf(width, 300, 1.0, "A window title of some length", Appearance::Light, state); };
    const TitleRenderer::Line wide = line(700, ActiveState::Active), narrow = line(161, ActiveState::Active);
    CHECK(narrow.image == wide.image);
    CHECK(narrow.visibleWidth < wide.visibleWidth);
    CHECK(line(700, ActiveState::Inactive).image != wide.image);
}

TEST_CASE("title: an empty string draws nothing") {
    CHECK(InkOf(MakeRenderer()->LineOf(480, 300, 1.0, "", Appearance::Light, ActiveState::Active)).Empty());
}

// The title's shaped advance with the explicit feature set (kern on) against all features off: a pair
// moves by exactly the GPOS kern value (Bold, font units; the earlier measurement), the title string's
// width is the shaped sum of that explicit set in points, and no feature outside the list changes it.
TEST_CASE("title: kerning is on with the explicit feature set, pairs move by their GPOS kern values") {
    std::unique_ptr<Text::FontFace> face = Text::FontFace::Load(TitleFontPath());
    REQUIRE(face != nullptr);
    const Text::SystemFontDescription description = Text::MakeTitleDescription();
    REQUIRE(Text::ApplyDescription(description, *face));
    const std::vector<Text::Feature> on = Text::TitleFeatures();
    const std::vector<Text::Feature> off = Text::AllFeaturesOff();
    Text::ShapeOptions onOptions, offOptions;
    onOptions.features = on;
    offOptions.features = off;
    struct Pair {
        const char* text;
        double kern;
    };
    for (const Pair& pair : {Pair{"To", -190.0}, Pair{"AV", -130.0}, Pair{"Wa", -125.0}}) {
        const Text::ShapedLine kerned = Text::Shape(*face, pair.text, onOptions);
        const Text::ShapedLine plain = Text::Shape(*face, pair.text, offOptions);
        REQUIRE(kerned.glyphs.size() == 2);
        REQUIRE(plain.glyphs.size() == 2);
        CHECK(kerned.glyphs[0].advance - plain.glyphs[0].advance == pair.kern);
        CHECK(kerned.glyphs[1].advance == plain.glyphs[1].advance);
        CHECK(kerned.TotalAdvance() - plain.TotalAdvance() == pair.kern);
    }
    // The title string: the renderer's width is the explicit set's shaped sum, tracking included.
    std::unique_ptr<TitleRenderer> renderer = MakeRenderer();
    for (const char* text : {"Glassier", "Window Title", "AV To Wave"}) {
        Text::ShapeOptions options;
        options.features = on;
        options.trackingUnits = description.trackingUnits;
        const Text::ShapedLine line = Text::Shape(*face, text, options);
        CHECK(renderer->TextWidth(text) == line.TotalAdvance() * description.pointSize / face->UnitsPerEm());
    }
    Text::ShapeOptions tracked;
    tracked.features = off;
    tracked.trackingUnits = description.trackingUnits;
    const Text::ShapedLine plainLine = Text::Shape(*face, "AV To Wave", tracked);
    CHECK(renderer->TextWidth("AV To Wave") < plainLine.TotalAdvance() * description.pointSize / face->UnitsPerEm());
}
