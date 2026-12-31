// The tool tips' times, place and lines (Notes\\AppKit\\ToolTip26B131.md).

#include <Glassier/Components/ToolTip.h>

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components;

namespace {

struct SixMeasure final : LabelMeasure {
    Size Measure(const std::string& utf8, double, double, std::vector<std::string>&) const override { return {6.0 * static_cast<double>(utf8.size()), 14.0}; }
};

} // namespace

TEST_CASE("Tool tip: it comes 1.5 seconds after the pointer came in, where the pointer is then, and stays while it moves") {
    ToolTipSession tips;
    CHECK(tips.Over(1, "one", {10.0, 10.0}, 0.0));
    CHECK_FALSE(tips.Over(1, "one", {20.0, 12.0}, 1.0));
    CHECK(tips.Step(1.0).value() == doctest::Approx(1.5));
    CHECK_FALSE(tips.Current().has_value());
    CHECK_FALSE(tips.Step(1.5).has_value());
    REQUIRE(tips.Current().has_value());
    CHECK(tips.Current()->text == "one");
    CHECK(tips.Current()->pointer.x == 20.0);
    // Another view's comes at once, and in the half second after one has gone in a quarter.
    CHECK(tips.Over(2, "two", {60.0, 12.0}, 3.0));
    tips.Step(3.0);
    CHECK(tips.Current()->text == "two");
    tips.Abort(4.0);
    CHECK_FALSE(tips.Current().has_value());
    tips.Over(std::nullopt, {}, {}, 4.1), tips.Over(1, "one", {}, 4.2);
    CHECK(tips.Step(4.2).value() == doctest::Approx(4.45));
}

TEST_CASE("Tool tip: it fades once the pointer has left, whole for a quarter of a second, then a tenth each twentieth") {
    ToolTipSession tips;
    tips.Over(1, "one", {}, 0.0), tips.Step(1.5);
    CHECK(tips.Over(std::nullopt, {}, {}, 2.0));
    tips.Step(2.25);
    CHECK(tips.Current()->opacity == doctest::Approx(1.0));
    CHECK(tips.Step(2.5).value() == doctest::Approx(2.55));
    CHECK(tips.Current()->opacity == doctest::Approx(0.5));
    CHECK_FALSE(tips.Step(2.75).has_value());
    CHECK_FALSE(tips.Current().has_value());
}

TEST_CASE("Tool tip: after a press there is none until the pointer comes in again") {
    ToolTipSession tips;
    tips.Over(1, "one", {}, 0.0);
    tips.Abort(1.0);
    CHECK_FALSE(tips.Over(1, "one", {}, 1.2));
    CHECK_FALSE(tips.Step(9.0).has_value());
    CHECK_FALSE(tips.Current().has_value());
}

TEST_CASE("Tool tip: under the pointer, held in the screen, and over the pointer at its bottom") {
    const Rect screen{0.0, 0.0, 800.0, 600.0};
    Rect at = PlaceToolTip({100.0, 100.0}, {60.0, 20.0}, screen);
    CHECK(at.x == 100.0);
    CHECK(at.y == 119.0);
    at = PlaceToolTip({790.0, 590.0}, {60.0, 20.0}, screen);
    CHECK(at.x == 739.0);
    CHECK(at.y == 552.0);
}

TEST_CASE("Tool tip: a line of its own size, and a long text in lines no wider than 500") {
    const SixMeasure measure;
    const ToolTipText one = LayOutToolTip("A short tip", measure, 1.0);
    CHECK(one.lines.size() == 1);
    CHECK(one.size.width == 78.0);
    CHECK(one.size.height == 20.0);
    std::string text;
    for (int i = 0; i < 60; ++i) text += "word ";
    const ToolTipText many = LayOutToolTip(text + "end", measure, 1.0);
    CHECK(many.lines.size() > 3);
    CHECK(many.size.width <= 512.0);
    CHECK(many.size.width >= 200.0);
}
