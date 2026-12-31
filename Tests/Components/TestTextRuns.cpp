// A text of several colours (Text of TextRuns): one text for its lines and its cut, a part for each colour of a line.
#include <Glassier/Components/Button.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>

#include <doctest/doctest.h>

#include <format>
#include <memory>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;

namespace {

constexpr Color kRed{1.0f, 0.0f, 0.0f, 1.0f}, kBlue{0.0f, 0.0f, 1.0f, 1.0f};

// What is drawn of "aa " in red and "bb cc" in blue, ten points to a character and sixteen to a line, in a width: the text of each part, its left, its top and its width.
std::string Drawn(double width, int limit = 0, bool mirrored = false) {
    Runtime::Element text = Components::Text({{"aa ", HierarchicalLevel::Primary, kRed}, {"bb cc", HierarchicalLevel::Primary, kBlue}});
    if (limit > 0) text = std::move(text).LineLimit(limit);
    Runtime::Graph graph(std::move(text).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>()));
    graph.Update(), graph.Layout({width, 100.0});
    Runtime::DrawList list = graph.Draw();
    if (mirrored) list.front().mirrored = true;
    std::vector<ControlOverlay> parts;
    AppendPrimitives(list, {}, parts);
    std::string out;
    for (const ControlOverlay& part : parts)
        out += std::format("[{}] {} {} {} {}\n", part.text, part.frame.x, part.frame.y, part.frame.width, part.color == kRed ? "red" : "blue");
    return out;
}

// The text and the colour of each part of three lines, the first word in red, the second in blue and the last in red.
std::string Marked() {
    Runtime::Graph graph(Components::Text({{"\u05D0\u05D0\n", HierarchicalLevel::Primary, kRed}, {"ab\n", HierarchicalLevel::Primary, kBlue}, {"\u05D1", HierarchicalLevel::Primary, kRed}})
                             .Environment<LabelMeasureKey>(std::make_shared<WideMeasure>()));
    graph.Update(), graph.Layout({200.0, 100.0});
    std::vector<ControlOverlay> parts;
    AppendPrimitives(graph.Draw(), {}, parts);
    std::string out;
    for (const ControlOverlay& part : parts) out += std::format("[{}] {}\n", part.text, part.color == kRed ? "red" : "blue");
    return out;
}

} // namespace

TEST_CASE("Text runs: each colour's part is where the whole line has its characters, over the lines and at the ellipsis") {
    CHECK(Drawn(200.0) == "[aa ] 0 0 30 red\n[bb cc] 30 0 50 blue\n");
    CHECK(Drawn(60.0) == "[aa ] 0 0 30 red\n[bb] 30 0 20 blue\n[cc] 0 16 20 blue\n");
    CHECK(Drawn(30.0) == "[aa] 0 0 20 red\n[bb] 0 16 20 blue\n[cc] 0 32 20 blue\n");
    // The ellipsis, three bytes and so thirty points of this measure, is of the colour it follows.
    CHECK(Drawn(70.0, 1) == "[aa ] 0 0 30 red\n[b" "\xE2\x80\xA6" "] 30 0 40 blue\n");
    CHECK(Drawn(50.0, 1) == "[aa\xE2\x80\xA6" "] 0 0 50 red\n");
    // Hebrew with a Latin line in it: the line's mark of its way is no part of the text, and the colours after it begin where they do.
    CHECK(Marked() == "[\u05D0\u05D0] red\n[\u200Fab] blue\n[\u05D1] red\n");
    // Turned over with the leaf, the parts are in their order again.
    CHECK(Drawn(200.0, 0, true) == "[aa ] 50 0 30 red\n[bb cc] 0 0 50 blue\n");
}
