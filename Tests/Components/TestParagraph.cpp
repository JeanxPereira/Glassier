// The paragraph's line breaking (Components/Paragraph): greedy at spaces over a LabelMeasure, headless.
#include <Glassier/Components/Paragraph.h>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("paragraph: words go to a line while they fit, the next word starts the next line") {
    FixedMeasure measure;
    std::vector<std::string> seams;
    const ParagraphLayout layout = LayoutParagraph(measure, "aaa bbb ccc", 13.0, 1.0, 50.0, seams);
    REQUIRE(layout.lines.size() == 2);
    CHECK(layout.lines[0].text == "aaa bbb");
    CHECK(layout.lines[1].text == "ccc");
    CHECK(layout.lines[0].size.width == 49.0);
    CHECK(layout.size.width == 49.0);
    CHECK(layout.size.height == 32.0);
    CHECK(layout.lineHeight == 16.0);
}

TEST_CASE("paragraph: a word wider than the line stays whole on a line of its own") {
    FixedMeasure measure;
    std::vector<std::string> seams;
    const ParagraphLayout layout = LayoutParagraph(measure, "a bbbbbbbbbb c", 13.0, 1.0, 30.0, seams);
    REQUIRE(layout.lines.size() == 3);
    CHECK(layout.lines[0].text == "a");
    CHECK(layout.lines[1].text == "bbbbbbbbbb");
    CHECK(layout.lines[2].text == "c");
}

TEST_CASE("paragraph: empty text has no line and no size, and the break rule is a named seam") {
    FixedMeasure measure;
    std::vector<std::string> seams;
    const ParagraphLayout layout = LayoutParagraph(measure, "", 13.0, 1.0, 100.0, seams);
    CHECK(layout.lines.empty());
    CHECK(layout.size.height == 0.0);
    LayoutParagraph(measure, "x y", 13.0, 1.0, 100.0, seams);
    REQUIRE(!seams.empty());
    CHECK(seams[0].rfind("ParagraphBreaking", 0) == 0);
}
