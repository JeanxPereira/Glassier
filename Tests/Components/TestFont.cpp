// The environment's font and what the views around a text change of it; Label's styles.
#include <Glassier/Components/Button.h>
#include <Glassier/Components/Font.h>
#include <Glassier/Components/Label.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;

namespace {

std::vector<ControlOverlay> Drawn(Runtime::Element view, double width = 400.0) {
    Runtime::Graph graph(std::move(view).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>()));
    graph.Update(), graph.Layout({width, 200.0});
    std::vector<ControlOverlay> parts;
    AppendPrimitives(graph.Draw(), {}, parts);
    return parts;
}
ControlOverlay First(Runtime::Element view, double width = 400.0) { return Drawn(std::move(view), width).at(0); }

} // namespace

TEST_CASE("Font: the nearest one is the text's, a text's own size wins, and the changes are over either") {
    CHECK(First(Components::Text("a").Font(Font::System(20)).Font(Font::System(30))).pointSize == 20.0);
    CHECK(First(Components::Text("a", 11.0).Font(Font::System(20))).pointSize == 11.0);
    const ControlOverlay heavy = First(Components::Text("a").Font(Font::System(20)).FontWeight(FontWeight::Heavy).Italic());
    CHECK(FaceOf(heavy).weight == FontWeight::Heavy);
    CHECK(FaceOf(heavy).italic);
    CHECK(heavy.pointSize == 20.0);
    CHECK_FALSE(FaceOf(First(Components::Text("a").Italic(false).Italic())).italic);
}

TEST_CASE("Font: a style's bold is its own") {
    CHECK(Font::Body().Bold().face.weight == FontWeight::Semibold);
    CHECK(Font::LargeTitle().Bold().face.weight == FontWeight::Bold);
    CHECK(Font::Headline().Bold().face.weight == FontWeight::Heavy);
}

TEST_CASE("ForegroundStyle: the levels below one colour are it fainter, and of three the last goes on") {
    const Color blue{0.0f, 0.0f, 1.0f, 1.0f}, red{1.0f, 0.0f, 0.0f, 1.0f}, green{0.0f, 1.0f, 0.0f, 1.0f};
    const auto color = [](HierarchicalLevel level, auto wrap) { return First(wrap(Components::Text("a", {}, level))).color; };
    const auto one = [&](Runtime::Element view) { return std::move(view).ForegroundStyle(blue); };
    const auto three = [&](Runtime::Element view) { return std::move(view).ForegroundStyle(blue, red, green); };
    CHECK(color(HierarchicalLevel::Primary, one) == blue);
    CHECK(color(HierarchicalLevel::Secondary, one).a == 0.5f);
    CHECK(color(HierarchicalLevel::Tertiary, one).a == 0.25f);
    CHECK(color(HierarchicalLevel::Secondary, three) == red);
    CHECK(color(HierarchicalLevel::Quaternary, three) == green);
    // A level in place of a colour goes one down in what is around it.
    CHECK(First(Components::Text("a").ForegroundStyle(HierarchicalLevel::Secondary).ForegroundStyle(blue, red, green)).color == red);
}

TEST_CASE("Text: the case is changed before the lines are made, and the lines are apart by their spacing") {
    CHECK(First(Components::Text("stra\u00DFe \u00E9").TextCase(TextCase::Uppercase)).text == "STRASSE \u00C9");
    CHECK(First(Components::Text("ABC").TextCase(TextCase::Lowercase)).text == "abc");
    const std::vector<ControlOverlay> lines = Drawn(Components::Text("aa bb").LineSpacing(5.0), 30.0);
    REQUIRE(lines.size() == 2);
    CHECK(lines[1].frame.y - lines[0].frame.y == lines[0].frame.height + 5.0);
}

TEST_CASE("Label: its style says which of the icon and the title is there") {
    const auto label = [] { return Label("Title", Components::Text("i")); };
    const auto texts = [](Runtime::Element view) {
        std::string out;
        for (const ControlOverlay& part : Drawn(std::move(view))) out += "[" + part.text + "]";
        return out;
    };
    CHECK(texts(label()) == "[i][Title]");
    CHECK(texts(label().LabelStyle(LabelStyle::IconOnly)) == "[i]");
    CHECK(texts(label().LabelStyle(LabelStyle::TitleOnly)) == "[Title]");
    const std::vector<ControlOverlay> both = Drawn(label());
    CHECK(both[1].frame.x - (both[0].frame.x + both[0].frame.width) == 8.0);
}
