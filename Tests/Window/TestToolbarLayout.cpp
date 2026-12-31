// NSToolbarView's layout of a unified toolbar (Window::LayoutToolbar): System Settings' toolbar, sections 33, 36 and 38 of
// Settings\SettingsWindow26B131.md.

#include <Glassier/Window/ToolbarLayout.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Window;

namespace {

using Item = ToolbarItemSpec;

ToolbarLayoutInput SettingsToolbar(double width) {
    ToolbarLayoutInput input;
    input.width = width, input.windowWidth = width, input.sidebarDividerPosition = 232.0;
    input.items = {Item{Item::Kind::SidebarTracking}, Item{Item::Kind::Icon, 2, true}, Item{Item::Kind::Icon, 2, true}, Item{Item::Kind::Title}};
    return input;
}

} // namespace

TEST_CASE("ToolbarLayout: the navigation pair shares one platter after the sidebar's separator") {
    const ToolbarLayout layout = LayoutToolbar(SettingsToolbar(740.0));
    REQUIRE(layout.platters.size() == 1);
    CHECK(layout.items[1].platter == 0);
    CHECK(layout.items[2].platter == 0);
    CHECK_FALSE(layout.items[3].platter);
    // Each item 40 wide (36 + the group's outer inset), abutting from the separator's end, its point and its inset of 4 past the divider.
    CHECK(layout.items[1].frame.x == doctest::Approx(237.0));
    CHECK(layout.items[1].frame.width == doctest::Approx(40.0));
    CHECK(layout.items[2].frame.x == doctest::Approx(277.0));
    CHECK(layout.items[2].frame.width == doctest::Approx(40.0));
    // The platter spans the icon parts: 72 x 36 at y 8.
    const Rect& p = layout.platters[0];
    CHECK(p.x == doctest::Approx(241.0));
    CHECK(p.width == doctest::Approx(72.0));
    CHECK(p.y == doctest::Approx(8.0));
    CHECK(p.height == doctest::Approx(36.0));
}

TEST_CASE("ToolbarLayout: the title follows the navigation items, padded 8 before and 4 after") {
    const ToolbarLayout layout = LayoutToolbar(SettingsToolbar(740.0));
    const ToolbarPlacedItem& title = layout.items[3];
    CHECK(title.frame.x == doctest::Approx(317.0));
    CHECK(title.frame.width == doctest::Approx(185.0));   // a quarter of the window
    CHECK(title.content.x == doctest::Approx(325.0));
    CHECK(title.content.width == doctest::Approx(173.0));
}

TEST_CASE("ToolbarLayout: a narrow window keeps the title's minimum, a cramped one gives it what is left") {
    CHECK(LayoutToolbar(SettingsToolbar(600.0)).items[3].frame.width == doctest::Approx(160.0));
    CHECK(LayoutToolbar(SettingsToolbar(400.0)).items[3].frame.width == doctest::Approx(83.0));
}

TEST_CASE("ToolbarLayout: platters split by glass behaviour and by isNavigational") {
    ToolbarLayoutInput input;
    input.width = 800.0, input.windowWidth = 800.0;
    input.items = {Item{Item::Kind::Icon, 2, true}, Item{Item::Kind::Icon, 2, false}, Item{Item::Kind::Icon, 1, false}, Item{Item::Kind::Icon, 2, false}};
    const ToolbarLayout layout = LayoutToolbar(input);
    CHECK(layout.platters.size() == 4);
    CHECK(layout.items[0].platter == 0);
    CHECK(layout.items[1].platter == 1);
    CHECK(layout.items[2].platter == 2);
    CHECK(layout.items[3].platter == 3);
    CHECK(layout.items[0].frame.x == doctest::Approx(4.0));   // the leading toolbar inset
}

TEST_CASE("ToolbarLayout: the sidebar's button stands at the sidebar's end, and after the window's buttons once it is gone") {
    ToolbarLayoutInput input = SettingsToolbar(740.0);
    input.leadingSpace = 100.0;
    input.items.insert(input.items.begin(), {Item{Item::Kind::FlexibleSpace}, Item{Item::Kind::Icon, 1, false}});
    const ToolbarLayout open = LayoutToolbar(input);
    CHECK(open.platters.size() == 2);
    CHECK(open.items[1].frame.x + open.items[1].frame.width == doctest::Approx(228.0));
    CHECK(open.items[3].frame.x == doctest::Approx(237.0));
    input.sidebarDividerPosition = 0.0;
    const ToolbarLayout gone = LayoutToolbar(input);
    CHECK(gone.items[1].frame.x == doctest::Approx(104.0));
    CHECK(gone.items[3].frame.x == doctest::Approx(157.0));
}

TEST_CASE("ToolbarLayout: a flexible space after the title sends what follows to the toolbar's end") {
    ToolbarLayoutInput input = SettingsToolbar(740.0);
    input.items.insert(input.items.end(), {Item{Item::Kind::FlexibleSpace}, Item{Item::Kind::Icon, 2, false}, Item{Item::Kind::Icon, 2, false}});
    const ToolbarLayout layout = LayoutToolbar(input);
    const Rect& last = layout.items.back().frame;
    CHECK(last.x + last.width == doctest::Approx(736.0));   // the trailing toolbar inset
    CHECK(layout.items[3].frame.x + layout.items[3].frame.width <= layout.items[5].frame.x);
}

TEST_CASE("ToolbarOverflow: what does not fit leaves from the end, the least priority first") {
    ToolbarLayoutInput input = SettingsToolbar(900.0);
    input.items.push_back(Item{Item::Kind::FlexibleSpace});
    for (int i = 0; i < 4; ++i) input.items.push_back(Item{Item::Kind::Icon, 2, false});
    CHECK(OverflowOf(input, 44.0).indicators.empty());
    // The detail's part begins at 237: 80 for the pair, 160 for the title, 8 for the space and 152 for the four, up to the 4 of the end.
    input.width = 641.0;
    CHECK(OverflowOf(input, 44.0).indicators.empty());
    input.width = 640.0;
    ToolbarOverflow over = OverflowOf(input, 44.0);
    CHECK(over.indicators == std::vector<std::size_t>{input.items.size()});
    // The button takes its own room.
    CHECK(over.clipped == std::vector<bool>{false, false, false, false, false, false, false, true, true});
    input.items[8].priority = 1000;
    over = OverflowOf(input, 44.0);
    CHECK(over.clipped == std::vector<bool>{false, false, false, false, false, false, true, true, false});
}

TEST_CASE("ToolbarOverflow: each part drops its own, and the sidebar keeps its first") {
    ToolbarLayoutInput input;
    input.width = input.windowWidth = 1000.0, input.leadingSpace = 80.0, input.sidebarDividerPosition = 159.0;
    input.items = {Item{Item::Kind::FlexibleSpace}, Item{Item::Kind::Icon, 1}, Item{Item::Kind::Icon, 1}, Item{Item::Kind::SidebarTracking}, Item{Item::Kind::Title}, Item{Item::Kind::Icon, 2}};
    const ToolbarOverflow over = OverflowOf(input, 44.0);
    CHECK(over.indicators == std::vector<std::size_t>{3});
    CHECK(over.clipped == std::vector<bool>{false, false, true, false, false, false});
    // A sidebar that is away has no part of its own.
    input.sidebarDividerPosition = 0.0;
    CHECK(OverflowOf(input, 44.0).indicators.empty());
}
