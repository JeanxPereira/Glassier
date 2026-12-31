// Text that shrinks to fit (Notes\\UIFoundation\\ScaleToFit26B131.md).

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components;

namespace {

// Every character half the size wide, every line as tall as the size.
struct HalfMeasure final : LabelMeasure {
    Size Measure(const std::string& utf8, double pointSize, double, std::vector<std::string>&) const override { return {0.5 * pointSize * static_cast<double>(utf8.size()), pointSize}; }
};

std::vector<ControlOverlay> Shown(Runtime::Element element, double width, double height) {
    HostingView view(std::move(element).Frame({.width = width, .height = height}), [](Size body) { return Rect{0.0, 0.0, body.width, body.height}; });
    HostingEnvironment environment;
    environment.measure = std::make_shared<HalfMeasure>();
    view.Layout({400.0, 400.0}, environment);
    std::vector<ControlOverlay> parts;
    AppendPrimitives(view.List(), view.Origin(), parts);
    return parts;
}

} // namespace

TEST_CASE("Text that shrinks: a line that fits is left alone, one that does not takes the largest size that fits, in quarters of a point") {
    // 10 characters at 20 are 100 wide.
    std::vector<ControlOverlay> parts = Shown(Components::Text("abcdefghij", 20.0).MinimumScaleFactor(0.5), 100.0, 40.0);
    REQUIRE(parts.size() == 1);
    CHECK(parts[0].pointSize == 20.0);
    parts = Shown(Components::Text("abcdefghij", 20.0).MinimumScaleFactor(0.5), 75.0, 40.0);
    REQUIRE(parts.size() == 1);
    CHECK(parts[0].text == "abcdefghij");
    CHECK(parts[0].pointSize == 15.0);
}

TEST_CASE("Text that shrinks: at its least size it ends in an ellipsis, and without the modifier it keeps its size") {
    std::vector<ControlOverlay> parts = Shown(Components::Text("abcdefghij", 20.0).LineLimit(1).MinimumScaleFactor(0.5), 40.0, 40.0);
    REQUIRE(parts.size() == 1);
    CHECK(parts[0].pointSize == 10.0);
    CHECK(parts[0].text != "abcdefghij");
    CHECK(parts[0].text.ends_with("\xE2\x80\xA6"));
    parts = Shown(Components::Text("abcdefghij", 20.0).LineLimit(1), 40.0, 40.0);
    REQUIRE(parts.size() == 1);
    CHECK(parts[0].pointSize == 20.0);
}

TEST_CASE("Text that shrinks: several lines shrink for the height, and for a word wider than the line") {
    ControlOverlay look;
    look.text = "aaaa bbbb cccc", look.pointSize = 20.0;
    // Three lines at 20 where there is room for 40: at 10 to 17 two words go in a line of 90, in 2 lines.
    std::vector<ControlOverlay> parts = Shown(TextBlock(look).MinimumScaleFactor(0.25), 60.0, 40.0);
    REQUIRE(parts.size() == 2);
    CHECK(parts[0].pointSize < 20.0);
    CHECK(parts[0].pointSize >= 13.0);
    look.text = "abcdefghij";
    parts = Shown(TextBlock(look).MinimumScaleFactor(0.25), 50.0, 100.0);
    REQUIRE(parts.size() == 1);
    CHECK(parts[0].pointSize == 10.0);
}
