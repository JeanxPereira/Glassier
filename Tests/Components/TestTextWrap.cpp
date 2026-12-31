// A Text in a place its line does not fit in (Notes\SwiftUICore\TextLayout26B131.md).

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components;

namespace {

// Every character half the size wide, every line as tall as the size, its baseline at four fifths.
struct HalfMeasure final : LabelMeasure {
    Size Measure(const std::string& utf8, double pointSize, double, std::vector<std::string>&) const override { return {0.5 * pointSize * static_cast<double>(std::ranges::count_if(utf8, [](char c) { return (c & 0xC0) != 0x80; })), pointSize}; }
    std::optional<double> Ascent(double pointSize, bool) const override { return 0.8 * pointSize; }
};

// The parts, counted from the element's own corner.
std::vector<ControlOverlay> Shown(Runtime::Element element) {
    HostingView view(std::move(element), [](Size body) { return Rect{0.0, 0.0, body.width, body.height}; });
    HostingEnvironment environment;
    environment.measure = std::make_shared<HalfMeasure>();
    view.Layout({400.0, 400.0}, environment);
    std::vector<ControlOverlay> parts;
    AppendPrimitives(view.List(), view.Origin(), parts);
    return parts;
}

std::vector<std::string> Lines(Runtime::Element element) {
    std::vector<std::string> lines;
    for (const ControlOverlay& part : Shown(std::move(element))) lines.push_back(part.text);
    return lines;
}

using Strings = std::vector<std::string>;

} // namespace

// At 20 a character is 10 wide and a line 20 high.
TEST_CASE("Text in lines: it is broken at its words where the width is less than its line, and is one line where it is not") {
    CHECK(Lines(Components::Text("aaaa bbbb cccc", 20.0).Frame({.width = 140.0})) == Strings{"aaaa bbbb cccc"});
    CHECK(Lines(Components::Text("aaaa bbbb cccc", 20.0).Frame({.width = 95.0})) == Strings{"aaaa bbbb", "cccc"});
    CHECK(Lines(Components::Text("aaaa bbbb cccc", 20.0).Frame({.width = 60.0})) == Strings{"aaaa", "bbbb", "cccc"});
    // A word wider than the line goes on in the next one, and a fixed size asks for nothing.
    CHECK(Lines(Components::Text("abcdefghij", 20.0).Frame({.width = 60.0})) == Strings{"abcdef", "ghij"});
    CHECK(Lines(Components::Text("aaaa bbbb cccc", 20.0).FixedSize(true, true).Frame({.width = 60.0})) == Strings{"aaaa bbbb cccc"});
}

TEST_CASE("Text in lines: only the lines the height has room for, one at the least, the last cut with an ellipsis") {
    CHECK(Lines(Components::Text("aaaa bbbb cccc", 20.0).Frame({.width = 60.0, .height = 40.0})) == Strings{"aaaa", "bbbb\u2026"});
    CHECK(Lines(Components::Text("aaaa bbbb cccc", 20.0).Frame({.width = 60.0, .height = 39.0})) == Strings{"aaaa\u2026"});
    CHECK(Lines(Components::Text("aaaa bbbb cccc", 20.0).Frame({.width = 60.0, .height = 5.0})) == Strings{"aaaa\u2026"});
}

TEST_CASE("Text in lines: at the least it is as wide as its widest character") {
    HostingView view(Components::Text("aaaa", 20.0).Frame({.width = 0.0}).Background(Shape(ShapeKind::Rectangle, Color{})), [](Size body) { return Rect{0.0, 0.0, body.width, body.height}; });
    HostingEnvironment environment;
    environment.measure = std::make_shared<HalfMeasure>();
    view.Layout({400.0, 400.0}, environment);
    for (const Runtime::DrawItem& item : view.List())
        if (item.kind == TextKind) CHECK(item.frame.width == 10.0);
}

TEST_CASE("Text in lines: LineLimit has at most its lines, for every text below, and nullopt takes it back") {
    CHECK(Lines(Components::Text("aaaa bbbb cccc", 20.0).LineLimit(2).Frame({.width = 60.0})) == Strings{"aaaa", "bbbb\u2026"});
    CHECK(Lines(Components::Text("aaaa bbbb cccc", 20.0).LineLimit(0).Frame({.width = 60.0})) == Strings{"aaaa\u2026"});
    CHECK(Lines(Components::Text("aaaa bbbb cccc", 20.0).LineLimit(std::nullopt).Frame({.width = 60.0}).LineLimit(1)).size() == 3);
}

TEST_CASE("Text in lines: a new line begins one, an empty one keeps its place, and a limit before the next is cut") {
    CHECK(Lines(Components::Text("aa\nbb", 20.0)) == Strings{"aa", "bb"});
    CHECK(Lines(Components::Text("aa\nbb", 20.0).LineLimit(1)) == Strings{"aa\u2026"});
    const std::vector<ControlOverlay> parts = Shown(Components::Text("aa\n\nbb\n", 20.0));
    REQUIRE(parts.size() == 2);
    CHECK(parts[1].frame.y - parts[0].frame.y == 40.0);
}

TEST_CASE("Text in lines: the lines stand in the widest one's width by the alignment") {
    const auto place = [](TextAlignment alignment) {
        const std::vector<ControlOverlay> parts = Shown(Components::Text("aaaaaa bb", 20.0).MultilineTextAlignment(alignment).Frame({.width = 60.0}));
        REQUIRE(parts.size() == 2);
        return parts[1].frame.x - parts[0].frame.x;
    };
    CHECK(place(TextAlignment::Leading) == 0.0);
    CHECK(place(TextAlignment::Center) == 20.0);
    CHECK(place(TextAlignment::Trailing) == 40.0);
}

TEST_CASE("Text in lines: its baselines are its first line's and its last one's") {
    const auto beside = [](Runtime::VerticalAlignment alignment) {
        const std::vector<ControlOverlay> parts = Shown(Runtime::HStack({alignment, 0.0}, Components::Text("aaaa bbbb", 20.0).Frame({.width = 60.0}), Components::Text("x", 10.0)));
        REQUIRE(parts.size() == 3);
        return parts[2].frame.y - parts[0].frame.y;
    };
    CHECK(beside(Runtime::VerticalAlignment::FirstTextBaseline) == doctest::Approx(8.0));
    CHECK(beside(Runtime::VerticalAlignment::LastTextBaseline) == doctest::Approx(28.0));
}
