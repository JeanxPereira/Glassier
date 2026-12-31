#define DOCTEST_CONFIG_IMPLEMENT
#include <Glassier/Text/FontFace.h>
#include <Glassier/Text/Rasterizer.h>
#include <Glassier/Text/Shaper.h>
#include <Glassier/Text/SystemFont.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include "../AppleResources.h"

using namespace Glassier;
using namespace Glassier::Text;

namespace {

std::filesystem::path FontPath() {
    return AssetFile(Glassier::Asset::SystemFont({}));
}

std::unique_ptr<FontFace> OpenWith(const SystemFontDescription& description) {
    std::unique_ptr<FontFace> face = FontFace::Load(FontPath());
    REQUIRE(face != nullptr);
    REQUIRE(ApplyDescription(description, *face));
    return face;
}

// Expected values: the font-table reader, one command per row, e.g.
//   re.exe font SFNS.ttf advance "Hello, world!" --pt 13 --instance Regular --axis opsz=17
// (the glyph id and the "= N units" of each glyph line, and the "sum with variation deltas" line).
// The reader sums HVAR deltas unrounded; the advances below are its per-glyph values.
struct Sample {
    const char* text;
    std::vector<std::uint32_t> ids;
    std::vector<double> regular;  // --instance Regular --axis opsz=17
    std::vector<double> bold;     // --instance Bold --axis opsz=17
    double regularSum, boldSum;
};

const Sample& Hello() {
    static const Sample sample{
        "Hello, world!",
        {112, 676, 772, 772, 816, 1446, 3, 945, 816, 860, 772, 666, 1379},
        {1520, 1170, 518, 518, 1210, 608, 576, 1586, 1210, 780, 518, 1258, 637},
        {1604, 1230.5, 604, 604, 1269, 712, 528, 1735, 1269, 891, 604, 1334, 729.5},
        12109, 13114};
    return sample;
}

const Sample& Mixed() {
    static const Sample sample{
        "Waveform Tofu: AV 2048 fi!",
        {304, 588, 939, 676, 708, 816, 860, 795, 3, 261, 816, 708, 907, 1449, 3, 19, 301, 3, 1312, 1308,
         1314, 1320, 3, 708, 739, 1379},
        {1982, 1130, 1110, 1170, 741, 1210, 780, 1782, 576, 1298, 1210, 741, 1195, 608, 576, 1380, 1380,
         576, 1236, 1290, 1318, 1308, 576, 741, 506, 637},
        {2067, 1207.5, 1193.5, 1230.5, 835.5, 1269, 891, 1909, 528, 1352, 1269, 835.5, 1284.5, 712, 528,
         1500, 1477, 528, 1317, 1402, 1407, 1421, 528, 835.5, 588, 729.5},
        27057, 28845};
    return sample;
}

// HarfBuzz adds roundf(HVAR delta) to the advance, so a half unit of the reader rounds away from zero.
double HarfBuzzRounding(double readerAdvance) { return std::round(readerAdvance); }

ShapedLine ShapeOff(const FontFace& face, const char* text, double tracking = 0.0, bool trackLast = true) {
    const std::vector<Feature> off = AllFeaturesOff();
    ShapeOptions options;
    options.features = off;
    options.trackingUnits = tracking;
    options.trackLastGlyph = trackLast;
    return Shape(face, text, options);
}

void CheckSample(const SystemFontDescription& description, const Sample& sample, bool bold) {
    const std::unique_ptr<FontFace> face = OpenWith(description);
    const ShapedLine line = ShapeOff(*face, sample.text);
    const std::vector<double>& reader = bold ? sample.bold : sample.regular;
    REQUIRE(line.glyphs.size() == sample.ids.size());
    double readerSum = 0.0;
    int halves = 0;
    for (std::size_t i = 0; i < line.glyphs.size(); ++i) {
        CHECK(line.glyphs[i].glyphId == sample.ids[i]);
        // Equal to the reader exactly, except where its HVAR sum has a half unit: HarfBuzz rounds it.
        const bool half = reader[i] != std::floor(reader[i]);
        if (half) {
            ++halves;
            std::cout << "  HVAR half unit: " << sample.text << " glyph " << i << " reader " << reader[i]
                      << " harfbuzz " << line.glyphs[i].advance << "\n";
        }
        CHECK(line.glyphs[i].advance == HarfBuzzRounding(reader[i]));
        if (!half) CHECK(line.glyphs[i].advance == reader[i]);
        CHECK(line.glyphs[i].xOffset == 0.0);
        CHECK(line.glyphs[i].yOffset == 0.0);
        readerSum += reader[i];
    }
    CHECK(readerSum == (bold ? sample.boldSum : sample.regularSum));
    const double total = line.TotalAdvance();
    std::cout << "  " << (bold ? "Bold " : "Regular ") << sample.text << ": reader sum " << readerSum
              << ", harfbuzz sum " << total << ", half units " << halves << "\n";
    CHECK(total == readerSum + 0.5 * halves);
}

double TotalCoverage(const Image& image) {
    double total = 0.0;
    for (int i = 3; i < static_cast<int>(image.rgba.size()); i += 4) total += image.rgba[i];
    return total;
}

struct Box {
    int left = 1 << 30, top = 1 << 30, right = -1, bottom = -1;
};

Box InkBox(const Image& image) {
    Box box;
    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            if (image.Pixel(x, y)[3] > 0.0f) {
                box.left = std::min(box.left, x);
                box.top = std::min(box.top, y);
                box.right = std::max(box.right, x);
                box.bottom = std::max(box.bottom, y);
            }
        }
    }
    return box;
}

LineImage Render(FontFace& face, const char* text, double scale, Point origin = {}) {
    const ShapedLine line = ShapeOff(face, text, -12.0);
    RasterOptions options;
    options.pointSize = 13.0;
    options.scale = scale;
    options.subpixelOrigin = origin;
    return RasterizeLine(face, line, options);
}

} // namespace

TEST_CASE("fvar axes and named instances: the title and body coordinates are the instances' own") {
    const std::unique_ptr<FontFace> face = FontFace::Load(FontPath());
    REQUIRE(face != nullptr);
    const std::vector<AxisInfo>& axes = face->Axes();
    REQUIRE(axes.size() == 4);
    const auto axis = [&](const char* name) {
        const std::uint32_t tag = Tag(name[0], name[1], name[2], name[3]);
        for (const AxisInfo& info : axes) if (info.tag == tag) return info;
        FAIL("axis not found");
        return AxisInfo{};
    };
    CHECK(axis("opsz").minimum == 17.0);
    CHECK(axis("opsz").defaultValue == 28.0);
    CHECK(axis("opsz").maximum == 96.0);
    CHECK(axis("wght").minimum == 1.0);
    CHECK(axis("wght").defaultValue == 400.0);
    CHECK(axis("wght").maximum == 1000.0);

    const std::vector<std::vector<double>> instances = face->NamedInstanceCoordinates();
    REQUIRE(instances.size() == 369);
    const auto check = [&](const SystemFontDescription& description, std::size_t instance) {
        for (const AxisValue& value : description.axes) {
            for (std::size_t i = 0; i < axes.size(); ++i) {
                // opsz is the clamp of the point size, not the instance's own 28.
                if (axes[i].tag == value.tag && value.tag != Tag('o', 'p', 's', 'z')) {
                    CHECK(instances[instance][i] == value.value);
                }
            }
        }
    };
    check(MakeBodyDescription(), 3);   // Regular
    check(MakeTitleDescription(), 6);  // Bold
}

TEST_CASE("trak of SFNS.ttf: Tight, Normal and Loose at 13 and 11 pt, and between sizes") {
    const std::unique_ptr<FontFace> face = FontFace::Load(FontPath());
    REQUIRE(face != nullptr);
    // re.exe font SFNS.ttf trak --pt 13 --pt 11
    CHECK(UnscaledTrackAmount(*face, -1.0, 13.0) == -40);
    CHECK(UnscaledTrackAmount(*face, 0.0, 13.0) == -12);
    CHECK(UnscaledTrackAmount(*face, 1.0, 13.0) == 16);
    CHECK(UnscaledTrackAmount(*face, -1.0, 11.0) == -16);
    CHECK(UnscaledTrackAmount(*face, 0.0, 11.0) == 12);
    CHECK(UnscaledTrackAmount(*face, 1.0, 11.0) == 40);
    // Between the 13 and 14 pt entries of Normal (-12, -22): -17 at 13.5.
    CHECK(UnscaledTrackAmount(*face, 0.0, 13.5) == -17);
    CHECK(MakeTitleDescription().trackingUnits == UnscaledTrackAmount(*face, 0.0, 13.0));
}

TEST_CASE("hhea metrics of the face and the line metrics of the title and the body") {
    const std::unique_ptr<FontFace> face = FontFace::Load(FontPath());
    REQUIRE(face != nullptr);
    CHECK(face->UnitsPerEm() == 2048);
    CHECK(face->Ascender() == 1980);
    CHECK(face->Descender() == -432);
    CHECK(face->LineGap() == 0);
    CHECK(face->ScaledAscender(13.0) == 12.568359375);
    CHECK(face->ScaledDescender(13.0) == -2.7421875);
    CHECK(face->ScaledLineGap(13.0) == 0.0);
    CHECK(face->ScaledAscender(11.0) == 10.634765625);

    const LineMetrics title = MakeLineMetrics(MakeTitleDescription(), *face);
    CHECK(title.ascent == 12.568359375);
    CHECK(title.descent == 2.7421875);
    CHECK(title.leading == doctest::Approx(0.689453125).epsilon(1e-12));
    CHECK(title.lineHeight == doctest::Approx(16.0).epsilon(1e-12));
    const LineMetrics body = MakeLineMetrics(MakeBodyDescription(), *face);
    CHECK(body.leading == 0.0);
    CHECK(body.lineHeight == 15.310546875);
}

TEST_CASE("the hhea metrics do not move with the axes (no MVAR record for them)") {
    const SystemFontDescription title = MakeTitleDescription();
    const std::unique_ptr<FontFace> face = OpenWith(title);
    CHECK(face->Ascender() == 1980);
    CHECK(face->Descender() == -432);
}

TEST_CASE("Shape: glyph ids and advances equal the font-table reader, Regular and Bold at opsz 17") {
    std::cout << "\n";
    for (const Sample* sample : {&Hello(), &Mixed()}) {
        SUBCASE((std::string("Regular ") + sample->text).c_str()) { CheckSample(MakeBodyDescription(), *sample, false); }
        SUBCASE((std::string("Bold ") + sample->text).c_str()) { CheckSample(MakeTitleDescription(), *sample, true); }
    }
}

TEST_CASE("Shape: the Normal track of -12 units per glyph takes Hello, world! from 76.863769531 to 75.873535156 pt") {
    const std::unique_ptr<FontFace> face = OpenWith(MakeBodyDescription());
    const ShapedLine plain = ShapeOff(*face, "Hello, world!");
    const ShapedLine tracked = ShapeOff(*face, "Hello, world!", -12.0);
    CHECK(plain.TotalAdvance() == 12109.0);
    CHECK(plain.TotalAdvance() * 13.0 / 2048.0 == doctest::Approx(76.863769531).epsilon(1e-10));
    // All 13 glyphs have a non-zero advance and every one takes the track, the last included.
    CHECK(tracked.TotalAdvance() == 11953.0);
    CHECK(tracked.TotalAdvance() * 13.0 / 2048.0 == doctest::Approx(75.873535156).epsilon(1e-10));
    for (std::size_t i = 0; i < tracked.glyphs.size(); ++i) {
        CHECK(tracked.glyphs[i].advance == plain.glyphs[i].advance - 12.0);
    }
    // The open item: whether the layout tracks the last glyph.
    CHECK(ShapeOff(*face, "Hello, world!", -12.0, false).TotalAdvance() == 11965.0);
}

TEST_CASE("Shape: a zero advance takes no track") {
    const std::unique_ptr<FontFace> face = OpenWith(MakeBodyDescription());
    // U+200B ZERO WIDTH SPACE is default-ignorable: HarfBuzz gives it a zero advance.
    const ShapedLine line = ShapeOff(*face, "a\xE2\x80\x8B" "b", -12.0);
    REQUIRE(line.glyphs.size() == 3);
    CHECK(line.glyphs[0].advance != 0.0);
    CHECK(line.glyphs[1].advance == 0.0);
    CHECK(line.glyphs[2].advance != 0.0);
    const ShapedLine plain = ShapeOff(*face, "a\xE2\x80\x8B" "b");
    CHECK(line.glyphs[0].advance == plain.glyphs[0].advance - 12.0);
    CHECK(line.glyphs[2].advance == plain.glyphs[2].advance - 12.0);
}

TEST_CASE("RasterizeLine: the ink lies within ascent and descent around the baseline") {
    const std::unique_ptr<FontFace> face = OpenWith(MakeBodyDescription());
    for (const double scale : {1.0, 2.0}) {
        const LineImage line = Render(*face, "Hello, world!", scale);
        const Box box = InkBox(line.image);
        REQUIRE(box.right >= 0);
        const double ascent = 12.568359375 * scale, descent = 2.7421875 * scale;
        CHECK(box.top >= std::floor(line.origin.y - ascent));
        CHECK(box.bottom < std::ceil(line.origin.y + descent));
        // The comma and 'l', 'd' reach well past the x-height and below the baseline.
        CHECK(box.top < line.origin.y - 9.0 * scale);
        CHECK(box.bottom >= line.origin.y);
        CHECK(box.left >= 0);
        CHECK(box.right < line.image.width);
    }
}

TEST_CASE("RasterizeLine: total coverage is stable under a subpixel shift") {
    const std::unique_ptr<FontFace> face = OpenWith(MakeBodyDescription());
    const double reference = TotalCoverage(Render(*face, "Hello, world!", 1.0).image);
    double worst = 0.0;
    for (const double x : {0.0, 0.25, 0.5, 0.75}) {
        for (const double y : {0.0, 0.3, 0.6}) {
            const double coverage = TotalCoverage(Render(*face, "Hello, world!", 1.0, {x, y}).image);
            worst = std::max(worst, std::fabs(coverage - reference) / reference);
        }
    }
    std::cout << "  coverage " << reference << ", worst relative change over 12 subpixel origins " << worst << "\n";
    CHECK(worst < 0.01);
}

TEST_CASE("RasterizeLine: scale 2 has four times the coverage of scale 1") {
    const std::unique_ptr<FontFace> face = OpenWith(MakeBodyDescription());
    for (const char* text : {"H", "Hello, world!"}) {
        const double one = TotalCoverage(Render(*face, text, 1.0).image);
        const double two = TotalCoverage(Render(*face, text, 2.0).image);
        std::cout << "  \"" << text << "\" coverage scale 1 " << one << ", scale 2 " << two << ", ratio " << two / one << "\n";
        CHECK(two / one == doctest::Approx(4.0).epsilon(0.02));
    }
}

TEST_CASE("RasterizeLine: Bold carries more ink than Regular for the same string") {
    const std::unique_ptr<FontFace> regular = OpenWith(MakeBodyDescription());
    const std::unique_ptr<FontFace> bold = OpenWith(MakeTitleDescription());
    CHECK(TotalCoverage(Render(*bold, "Hello, world!", 2.0).image) > TotalCoverage(Render(*regular, "Hello, world!", 2.0).image));
}

int main(int argc, char** argv) {
    if (FontPath().empty()) {
        std::cout << "NOT VERIFIED: Assets/System/Library/Fonts/SFNS.ttf is absent; run ExtractApple from the repository root\n";
        return 2;
    }
    if (SymbolRoot().empty()) {
        std::cout << "NOT VERIFIED: the CoreGlyphs catalog is absent under Assets; run ExtractApple from the repository root\n";
        return 2;
    }
    doctest::Context context(argc, argv);
    return context.run();
}
