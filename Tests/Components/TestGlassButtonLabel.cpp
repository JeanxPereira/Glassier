// The glass button's label (26B131): the font that reaches it (Font._system(controlSize:), written inside MacGlassButton's own
// font) and a Label with a symbol (TitleAndIconLabelStyle: the icon, then the title, centred on the title's line). The font sizes
// are checked against Apple's +[NSFont systemFontSizeForControlSize:] run by `re judge` (SystemFontSize.txt, written by
// Glassier-Evidence\Tools\Glass\GlassButtonCases.py); without it that case prints NOT VERIFIED and fails.

#include <Glassier/Components/Button.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Symbol/Glyph.h>
#include <Glassier/Symbol/Outline.h>
#include <Glassier/Symbol/SymbolCatalog.h>
#include <Glassier/Text/FontFace.h>
#include <Glassier/Text/Rasterizer.h>
#include <Glassier/Text/Shaper.h>
#include <Glassier/Text/SystemFont.h>
#include <Glassier/Window/Title.h>

#include <doctest/doctest.h>

#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

// A title 7 points a byte wide and 16 high; a symbol as wide and high as its point size. Records the sizes asked for.
class SymbolMeasure final : public LabelMeasure {
public:
    mutable double titlePoint = 0.0;
    mutable double symbolPoint = 0.0;
    Size Measure(const std::string& utf8, double pointSize, double, std::vector<std::string>&) const override {
        titlePoint = pointSize;
        return {7.0 * static_cast<double>(utf8.size()), 16.0};
    }
    std::optional<Size> MeasureSymbol(const std::string&, double pointSize, double, std::vector<std::string>&) const override {
        symbolPoint = pointSize;
        return Size{pointSize, pointSize};
    }
};

DrawItem OneButton(std::shared_ptr<const LabelMeasure> measure, Element button, ControlSize controlSize) {
    Graph graph(std::move(HStack({}, std::move(button)))
                    .Environment<LabelMeasureKey>(std::move(measure))
                    .Environment<ControlSizeKey>(controlSize)
                    .Environment<ButtonStyleKey>(ButtonStyle::GlassStyle()));
    graph.Update();
    graph.Layout({600, 200});
    for (const DrawItem& item : graph.Draw())
        if (item.kind == GlassButtonKind) return item;
    FAIL("no button");
    return {};
}

const GlassButtonDrawing& DrawingOf(const DrawItem& item) {
    return *static_cast<const GlassButtonDrawing*>(item.payload.get());
}

} // namespace

TEST_CASE("GlassButtonLabel: the label's font is the system font of the control size") {
    CHECK(NSControlSizeOf(ControlSize::Mini) == 2);
    CHECK(NSControlSizeOf(ControlSize::Small) == 1);
    CHECK(NSControlSizeOf(ControlSize::Regular) == 0);
    CHECK(NSControlSizeOf(ControlSize::Large) == 3);
    CHECK(NSControlSizeOf(ControlSize::ExtraLarge) == 4);
    CHECK(GlassButtonLabelFontSize(ControlSize::Mini) == 9.0);
    CHECK(GlassButtonLabelFontSize(ControlSize::Small) == 11.0);
    CHECK(GlassButtonLabelFontSize(ControlSize::Regular) == 13.0);

    auto measure = std::make_shared<SymbolMeasure>();
    OneButton(measure, Button("Go"), ControlSize::Mini);
    CHECK(measure->titlePoint == 9.0);

    const auto file = AppleResource("DesignLibrary/GlassButton/SystemFontSize.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/GlassButton/SystemFontSize.txt is absent\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        int nsControlSize = 0;
        std::string bits;
        fields >> nsControlSize >> bits;
        for (int size = 0; size < 5; ++size) {
            const ControlSize controlSize = static_cast<ControlSize>(size);
            if (NSControlSizeOf(controlSize) != nsControlSize) continue;
            INFO(line);
            CHECK(GlassButtonLabelFontSize(controlSize) ==
                  std::bit_cast<double>(static_cast<std::uint64_t>(std::stoull(bits, nullptr, 16))));
            ++cases;
        }
    }
    CHECK(cases == 5);
    std::cout << "[GlassButtonLabel] " << cases << " judged font sizes from " << file.string() << "\n";
}

TEST_CASE("GlassButtonLabel: a symbol and a title, the symbol at the font's point size, 8 points apart, centred") {
    auto measure = std::make_shared<SymbolMeasure>();
    const DrawItem item = OneButton(measure, Button("Save", "square.and.arrow.down"), ControlSize::Large);
    const GlassButtonDrawing& drawing = DrawingOf(item);
    CHECK(measure->symbolPoint == 13.0);
    REQUIRE(drawing.icon.has_value());
    CHECK(drawing.icon->width == 13.0);
    CHECK(GlassButtonLabelIconSpacing == 8.0);
    // The label: 13 + 8 + 28 wide, the taller of 16 and 13 high.
    CHECK(drawing.label.width == 13.0 + 8.0 + 28.0);
    CHECK(drawing.label.height == 16.0);
    CHECK(item.frame.width == drawing.label.width + 2.0 * GlassButtonIdealLength(MacSizeClass::Large, drawing.shape));

    std::vector<std::string> seams;
    const std::vector<GlassButtonPart> parts = GlassButtonParts(drawing, {item.frame.width, item.frame.height}, &seams);
    const GlassButtonPart* symbol = nullptr;
    const GlassButtonPart* title = nullptr;
    for (const GlassButtonPart& part : parts) {
        if (part.kind == GlassButtonPart::Kind::Symbol) symbol = &part;
        if (part.kind == GlassButtonPart::Kind::Label) title = &part;
    }
    REQUIRE(symbol);
    REQUIRE(title);
    const double padding = GlassButtonVerticalPadding(MacSizeClass::Large);
    const double leading = GlassButtonIdealLength(MacSizeClass::Large, drawing.shape);
    CHECK(symbol->frame.x == leading);
    CHECK(symbol->frame.y == padding + 1.5); // centred on the 16-point title line
    CHECK(title->frame.x == leading + 13.0 + 8.0);
    CHECK(title->frame.width == 28.0);
    CHECK(symbol->color.has_value());
    for (const std::string& seam : seams) CHECK(seam.find("LabelIcon:") == std::string::npos);
}

TEST_CASE("GlassButtonLabel: without a symbol measure the label is the title and the seam is named") {
    class TitleOnly final : public LabelMeasure {
    public:
        Size Measure(const std::string& utf8, double, double, std::vector<std::string>&) const override {
            return {7.0 * static_cast<double>(utf8.size()), 16.0};
        }
    };
    const DrawItem item = OneButton(std::make_shared<TitleOnly>(), Button("Save", "square"), ControlSize::Regular);
    const GlassButtonDrawing& drawing = DrawingOf(item);
    CHECK_FALSE(drawing.icon.has_value());
    CHECK(drawing.label.width == 28.0);
    bool named = false;
    for (const std::string& seam : drawing.seams) named = named || seam.find("LabelSymbol") != std::string::npos;
    CHECK(named);
}

// The system measure with the symbols' catalog: the symbol at the font's point size, medium (no imageScale: glyph size 2,
// continuous size 1.276), regular weight, sized as Image.LayoutMetrics' content box at the scale.
TEST_CASE("GlassButtonLabel: the system measure sizes square.and.arrow.up at the label's font, medium, regular") {
    const std::filesystem::path font = AssetFile(Glassier::Asset::SystemFont({}));
    const std::filesystem::path symbols = SymbolRoot();
    if (font.empty() || symbols.empty()) {
        Unverified() << "NOT VERIFIED: no Assets/System/Library/Fonts/SFNS.ttf or CoreGlyphs catalog under Assets (ExtractApple copies them)\n";
        return;
    }
    std::string error;
    const std::unique_ptr<LabelMeasure> measure = MakeSystemLabelMeasure(font, &error, symbols);
    REQUIRE_MESSAGE(measure != nullptr, error);
    Symbol::SymbolOutline outline;
    REQUIRE_MESSAGE(Symbol::LoadSymbol(symbols, "square.and.arrow.up", &outline, &error), error);
    Symbol::MixedGlyph glyph;
    REQUIRE_MESSAGE(Symbol::MixGlyph(outline, Symbol::MediumRegularScalars, &glyph, &error), error);
    for (const double scale : {1.0, 2.0}) {
        std::vector<std::string> seams;
        const std::optional<Size> size = measure->MeasureSymbol("square.and.arrow.up", 13.0, scale, seams);
        REQUIRE(size.has_value());
        const Symbol::GlyphLayout layout = Symbol::LayoutGlyph(glyph, scale, 13.0 / glyph.referencePointSize);
        CHECK(size->width == layout.content.width);
        CHECK(size->height == layout.content.height);
        CHECK(size->width > 8.0);
        CHECK(size->height > 12.0);
        std::cout << "glass button label: square.and.arrow.up at 13 pt, scale " << scale << ": " << size->width << " x "
                  << size->height << "\n";
    }
    std::vector<std::string> seams;
    CHECK_FALSE(measure->MeasureSymbol("no.such.symbol", 13.0, 1.0, seams).has_value());
}

// A line past its width ends in an ellipsis in its own weight: what fits is drawn as the whole line's beginning is.
TEST_CASE("LabelRasterCache: a line cut at its end keeps its weight") {
    const std::filesystem::path font = AssetFile(Glassier::Asset::SystemFont({}));
    if (font.empty()) {
        Unverified() << "NOT VERIFIED: Assets/System/Library/Fonts/SFNS.ttf is absent\n";
        return;
    }
    auto face = Text::FontFace::Load(font);
    REQUIRE(face != nullptr);
    LabelRasterCache cache;
    const Color black{0.0f, 0.0f, 0.0f, 1.0f};
    LineSqueeze cut;
    cut.width = 60.0;
    const LabelTextRaster semibold = *cache.Line(*face, "Several words in a row", 13.0, black, 2.0, {.weight = Text::FontWeight::Semibold}, 0.0, cut);
    const LabelTextRaster regular = *cache.Line(*face, "Several words in a row", 13.0, black, 2.0, Text::TextFace{}, 0.0, cut);
    CHECK(semibold.layer.image.rgba != regular.layer.image.rgba);
}

// The painters' raster cache: a label's text or symbol rasterized once per (text or symbol, font, point size, weight, colour,
// scale) and answered from the cache after, its pixels those RasterizeLine and RasterizeGlyph give; the least recently used is
// dropped past the capacity.
TEST_CASE("LabelRasterCache: a text and a symbol are rasterized once per key, as the rasterizers give them") {
    const std::filesystem::path font = AssetFile(Glassier::Asset::SystemFont({}));
    const std::filesystem::path symbols = SymbolRoot();
    if (font.empty() || symbols.empty()) {
        Unverified() << "NOT VERIFIED: Assets/System/Library/Fonts/SFNS.ttf or the CoreGlyphs catalog under Assets is absent\n";
        return;
    }
    auto face = Text::FontFace::Load(font);
    REQUIRE(face != nullptr);
    LabelRasterCache cache;
    const Color black{0.0f, 0.0f, 0.0f, 0.85f};

    LabelTextRaster* text = cache.Line(*face, "Share", 13.0, black, 2.0);
    REQUIRE(text != nullptr);
    CHECK(cache.Rasterizations() == 1);
    // What the painters drew before the cache: the body description at the size, the title's features, the last glyph tracked.
    Text::SystemFontDescription description = Text::MakeBodyDescription();
    description.pointSize = 13.0;
    REQUIRE(Text::ApplyDescription(description, *face));
    Text::ShapeOptions options;
    const std::vector<Text::Feature> features = Text::TitleFeatures();
    options.features = features;
    options.trackingUnits = description.trackingUnits;
    options.trackLastGlyph = true;
    Text::RasterOptions raster;
    raster.pointSize = 13.0;
    raster.scale = 2.0;
    raster.color = black;
    const Text::LineImage line = Text::RasterizeLine(*face, Text::Shape(*face, "Share", options), raster);
    CHECK(text->layer.image.width == line.image.width);
    CHECK(text->layer.image.height == line.image.height);
    CHECK(text->layer.image.rgba == line.image.rgba);
    CHECK(text->origin.x == line.origin.x);
    CHECK(text->origin.y == line.origin.y);
    CHECK(text->ascent == Window::MakeTitleCell(Text::MakeLineMetrics(description, *face)).ascent);

    CHECK(cache.Line(*face, "Share", 13.0, black, 2.0) == text);
    CHECK(cache.Rasterizations() == 1);
    // Another colour, size or scale is another raster.
    cache.Line(*face, "Share", 13.0, Color{1.0f, 1.0f, 1.0f, 1.0f}, 2.0);
    cache.Line(*face, "Share", 11.0, black, 2.0);
    cache.Line(*face, "Share", 13.0, black, 1.0);
    CHECK(cache.Rasterizations() == 4);

    LabelSymbolRaster* symbol = cache.Glyph(symbols, "square.and.arrow.up", Symbol::MediumRegularScalars, 13.0, 2.0, black);
    REQUIRE(symbol != nullptr);
    CHECK(cache.Rasterizations() == 5);
    Symbol::MixedGlyph glyph;
    std::string error;
    REQUIRE(LabelSymbolGlyph(symbols, "square.and.arrow.up", &glyph, &error));
    const Symbol::GlyphLayout layout = LabelSymbolLayout(glyph, 13.0, 2.0);
    const Image expected = Symbol::RasterizeGlyph(glyph, layout, 2.0, black);
    CHECK(symbol->layer.image.rgba == expected.rgba);
    CHECK(symbol->content.width == layout.content.width);
    CHECK(symbol->content.height == layout.content.height);
    CHECK(cache.Glyph(symbols, "square.and.arrow.up", Symbol::MediumRegularScalars, 13.0, 2.0, black) == symbol);
    CHECK(cache.Rasterizations() == 5);
    // Another weight (the toolbar's medium row) is another raster; a symbol without an outline is none.
    CHECK(cache.Glyph(symbols, "square.and.arrow.up", Symbol::MediumMediumScalars, 13.0, 2.0, black) != nullptr);
    CHECK(cache.Rasterizations() == 6);
    CHECK(cache.Glyph(symbols, "no.such.symbol", Symbol::MediumRegularScalars, 13.0, 2.0, black) == nullptr);

    // Bounded: past the capacity the least recently used text is rasterized anew.
    for (std::size_t i = 0; i < LabelRasterCache::kCapacity; ++i)
        cache.Line(*face, "Label " + std::to_string(i), 13.0, black, 1.0);
    CHECK(cache.Texts() == LabelRasterCache::kCapacity);
    const std::size_t before = cache.Rasterizations();
    cache.Line(*face, "Share", 13.0, black, 2.0);
    CHECK(cache.Rasterizations() == before + 1);
}
