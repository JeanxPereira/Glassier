// The macOS glass search field on the Runtime, headless (DesignLibrary's MacEngineeringSearchField hosted by AppKit's
// NSSearchFieldAquaduckVisualProvider, 26B131): its frame in a toolbar, the parts against the read metrics, and the lengths
// checked against Apple's own functions run by `re judge` (Glassier-Evidence\Tools\Glass\SearchFieldCases.py writes them into
// GlassierReferences\DesignLibrary\SearchField, gitignored; without them those cases print NOT VERIFIED and fail).

#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/SearchField.h>
#include <Glassier/Components/SearchSuggestions.h>
#include <Glassier/Symbol/Glyph.h>
#include <Glassier/Symbol/Outline.h>
#include <Glassier/Symbol/SymbolCatalog.h>

#include <doctest/doctest.h>

#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

std::uint64_t Bits(const std::string& hex) {
    return static_cast<std::uint64_t>(std::stoull(hex, nullptr, 16));
}

std::vector<DrawItem> Fields(const DrawList& list) {
    std::vector<DrawItem> out;
    for (const DrawItem& item : list)
        if (item.kind == SearchFieldKind) out.push_back(item);
    return out;
}

const SearchFieldDrawing& DrawingOf(const DrawItem& item) {
    return *static_cast<const SearchFieldDrawing*>(item.payload.get());
}

std::vector<SearchFieldPart> OfKind(const std::vector<SearchFieldPart>& parts, SearchFieldPart::Kind kind) {
    std::vector<SearchFieldPart> out;
    for (const SearchFieldPart& part : parts)
        if (part.kind == kind) out.push_back(part);
    return out;
}

} // namespace

TEST_CASE("SearchField: the vertical padding and BaselineLayout against the judged cases") {
    for (const char* name : {"DesignLibrary/SearchField/VerticalPadding.txt", "DesignLibrary/SearchField/BaselineLayout.txt"}) {
        const auto path = AppleResource(name);
        if (path.empty()) {
            Unverified() << "NOT VERIFIED: GlassierReferences/" << name << " is absent\n";
            continue;
        }
        std::ifstream in(path);
        std::string line;
        int cases = 0;
        while (std::getline(in, line)) {
            if (line.empty() || line[0] == '#') continue;
            std::istringstream row(line);
            std::string what;
            int sizeClass = 0;
            row >> what >> sizeClass;
            const auto sc = static_cast<MacSizeClass>(sizeClass);
            if (what == "min" || what == "ideal") {
                std::string bits;
                row >> bits;
                const double ours = what == "min" ? SearchFieldVerticalMinLength(sc) : SearchFieldVerticalIdealLength(sc);
                CHECK(std::bit_cast<std::uint64_t>(ours) == Bits(bits));
            } else {
                int shape = 0;
                std::string x0, x1;
                row >> shape >> x0 >> x1;
                // Shape 2 is a rounded rectangle (nil); the field's own shape is the capsule (5), as is the circle (6).
                if (shape == 2) {
                    CHECK(Bits(x1) == 1);
                    continue;
                }
                CHECK(Bits(x1) == 0);
                const double ours = what == "height" ? SearchFieldHeight(sc) : SearchFieldBaseline(sc);
                CHECK(std::bit_cast<std::uint64_t>(ours) == Bits(x0));
            }
            ++cases;
        }
        CHECK(cases > 0);
    }
}

TEST_CASE("SearchField: in a toolbar it is extraLarge, 36 tall, and as wide as the toolbar item allows") {
    Graph graph(SearchField("Search"));
    graph.Update();
    graph.Layout({1000, 100});
    std::vector<DrawItem> fields = Fields(graph.Draw());
    REQUIRE(fields.size() == 1);
    CHECK(fields[0].frame.width == 325.0);
    CHECK(fields[0].frame.height == 36.0);
    CHECK(DrawingOf(fields[0]).controlSize == ControlSize::ExtraLarge);
    CHECK(DrawingOf(fields[0]).sizeClass == MacSizeClass::XLarge);

    Graph narrow(SearchField("Search"));
    narrow.Update();
    narrow.Layout({100, 100});
    CHECK(Fields(narrow.Draw())[0].frame.width == 160.0);

    SearchFieldDrawing drawing;
    CHECK(SearchFieldSize(drawing, ProposedSize{}).width == 240.0);
    CHECK(SearchFieldSize(drawing, ProposedSize{}).height == 36.0);
}

TEST_CASE("SearchField: text with the cancel button, in a bar, and disabled") {
    SearchFieldDrawing drawing;
    drawing.text = "glass";
    drawing.cancelVisible = true;
    drawing.label = {40.0, 16.0};
    std::vector<SearchFieldPart> parts = SearchFieldParts(drawing, {240.0, 36.0});
    REQUIRE(OfKind(parts, SearchFieldPart::Kind::Text).size() == 1);
    CHECK(OfKind(parts, SearchFieldPart::Kind::Placeholder).empty());
    const std::vector<SearchFieldPart> cancel = OfKind(parts, SearchFieldPart::Kind::CancelSymbol);
    REQUIRE(cancel.size() == 1);
    CHECK(cancel[0].frame.x == 204.0);
    CHECK(cancel[0].frame.width == 36.0);
    CHECK(cancel[0].frame.height == 36.0);
    CHECK(cancel[0].symbol == "xmark.circle.fill");

    drawing.inBar = true;
    parts = SearchFieldParts(drawing, {240.0, 36.0});
    CHECK(OfKind(parts, SearchFieldPart::Kind::Glass).empty());
    CHECK(OfKind(parts, SearchFieldPart::Kind::Fill).empty());

    drawing.inBar = false;
    drawing.disabled = true;
    drawing.appearance = Appearance::Dark;
    parts = SearchFieldParts(drawing, {240.0, 36.0});
    CHECK(OfKind(parts, SearchFieldPart::Kind::Fill)[0].opacity == 0.5);
}

TEST_CASE("SearchField: outside a toolbar it takes the environment's control size and the regular symbol weight") {
    Graph graph(std::move(Element(SearchFieldView{"Search", {}, false, false, false, false})).Environment<ControlSizeKey>(ControlSize::Regular));
    graph.Update();
    graph.Layout({300, 100});
    std::vector<DrawItem> fields = Fields(graph.Draw());
    REQUIRE(fields.size() == 1);
    CHECK(fields[0].frame.height == 24.0);
    const SearchFieldDrawing& drawing = DrawingOf(fields[0]);
    CHECK(drawing.sizeClass == MacSizeClass::Medium);
    const std::vector<SearchFieldPart> parts = SearchFieldParts(drawing, {fields[0].frame.width, fields[0].frame.height});
    const std::vector<SearchFieldPart> search = OfKind(parts, SearchFieldPart::Kind::SearchSymbol);
    REQUIRE(search.size() == 1);
    CHECK(search[0].frame.width == 21.0);
    CHECK(search[0].frame.height == 24.0);
    CHECK(search[0].weight == SymbolWeight::Regular);
}

// The search field's symbols as AppKit asks for them in a toolbar (scale medium, weight medium): both outlines mix at the mutator's
// (1.276, 0.23) row. xmark.circle.fill's ultralight master opens a path with a move of more than one pair (a move and lines,
// CoreSVG's CGSVGPathCreateCGPath), so its point counts agree with the other masters only when that move is read so.
TEST_CASE("SearchField: magnifyingglass and xmark.circle.fill mix at the medium size and weight") {
    const std::filesystem::path symbols = SymbolRoot();
    for (const char* name : {SearchFieldSearchSymbol, SearchFieldCancelSymbol}) {
        if (symbols.empty()) {
            Unverified() << "NOT VERIFIED: no CoreGlyphs catalog under Assets for " << name << " (ExtractApple copies it)\n";
            continue;
        }
        Symbol::SymbolOutline outline;
        std::string error;
        REQUIRE_MESSAGE(Symbol::LoadSymbol(symbols, name, &outline, &error), error);
        Symbol::MixedGlyph glyph;
        REQUIRE_MESSAGE(Symbol::MixGlyph(outline, Symbol::MediumMediumScalars, &glyph, &error), error);
        CHECK_FALSE(glyph.layers.empty());
        CHECK(glyph.canvasWidth > 0.0);
    }
}

TEST_CASE("search suggestions: the place under the field and the rows the arrows reach") {
    const SuggestionsPlace wide = PlaceSuggestions({100.0, 10.0, 240.0, 28.0}, {800.0, 600.0});
    CHECK(wide.x == 93.0);
    CHECK(wide.y == 41.0);
    CHECK(wide.width == 254.0);
    CHECK(wide.room == 558.0);
    CHECK(PlaceSuggestions({100.0, 10.0, 90.0, 28.0}, {800.0, 600.0}).width == 214.0);
    CHECK(PlaceSuggestions({700.0, 10.0, 90.0, 28.0}, {800.0, 600.0}).x == 586.0);
    CHECK(NextSuggestion(std::nullopt, 3, true) == 0u);
    CHECK_FALSE(NextSuggestion(std::nullopt, 3, false).has_value());
    CHECK(NextSuggestion(2, 3, true) == 2u);
    CHECK(NextSuggestion(0, 3, false) == 0u);
    CHECK_FALSE(NextSuggestion(std::nullopt, 0, true).has_value());
}
