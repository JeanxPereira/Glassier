// SidebarListStyle over an NSTableView source list as a view (Components::SidebarListView), by the frames its layout gives.

#include <Glassier/Components/Button.h>
#include <Glassier/Components/SidebarList.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Components/ViewTree.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Components;

namespace {

Runtime::Element Box(double side) {
    Runtime::LeafOptions leaf;
    leaf.kind = "Icon", leaf.sizing = [side](const Runtime::ProposedSize&) { return Size{side, side}; };
    return Runtime::Leaf(std::move(leaf));
}

struct Laid {
    std::string chosen;
    Runtime::Graph graph;
    Laid(SidebarRowSize size, bool search) : graph(Make(size, search, chosen)) {
        graph.Update();
        graph.Layout({232.0, 500.0});
    }
    static Runtime::Element Make(SidebarRowSize size, bool search, std::string& chosen) {
        SidebarListView list;
        list.size = size;
        list.rows = {{"a", "Appearance", Box(24.0).Id("icon.a")}, {"b", "Wallpaper", Box(24.0)}};
        list.selection = "b";
        list.select = [&chosen](const std::string& id) { chosen = id; };
        Runtime::Element rows = Runtime::Element(std::move(list)).Id("list");
        return search ? SidebarSearchable(std::move(rows), EditedSearchField("Search", "", nullptr, false).Id("search")).Environment<SidebarColumnKey>(true) : std::move(rows);
    }
};

} // namespace

TEST_CASE("SidebarList: medium rows from the top padding, the icon centred in its column, the rows as wide as the list") {
    Laid laid(SidebarRowSize::Medium, false);
    auto frames = laid.graph.Frames();
    CHECK(frames["a"].y == doctest::Approx(10.0));
    CHECK(frames["b"].y == doctest::Approx(42.0));
    CHECK(frames["b"].width == doctest::Approx(232.0));
    CHECK(frames["icon.a"].x == doctest::Approx(17.0));   // 24 in a column of 26 from 16
    CHECK(frames["list"].height == doctest::Approx(74.0));
}

TEST_CASE("SidebarList: the row size changes the rows' height") {
    Laid large(SidebarRowSize::Large, false), small(SidebarRowSize::Small, false);
    CHECK(large.graph.Frames()["a"].height == doctest::Approx(40.0));
    CHECK(small.graph.Frames()["a"].height == doctest::Approx(24.0));
}

TEST_CASE("SidebarList: a search field stays over the list, 9 from the column's top and from the first row and 10 from its sides") {
    Laid laid(SidebarRowSize::Medium, true);
    auto frames = laid.graph.Frames();
    CHECK(frames["search"].x == doctest::Approx(10.0));
    CHECK(frames["search"].y == doctest::Approx(9.0));
    CHECK(frames["search"].width == doctest::Approx(212.0));
    CHECK(frames["search"].height == doctest::Approx(28.0));
    CHECK(frames["a"].y == doctest::Approx(46.0));
}

TEST_CASE("SidebarList: a press anywhere on a row chooses it, beside its cell too") {
    Laid laid(SidebarRowSize::Medium, false);
    Runtime::InputRouter router;
    router.SetList(laid.graph.Draw(), {0.0, 52.0});
    CHECK(router.Pointer(Runtime::PointerPhase::Down, {3.0, 52.0 + 50.0}));
    CHECK(laid.chosen == "b");
    CHECK_FALSE(router.Takes({100.0, 52.0 + 5.0}));   // the top padding
}

TEST_CASE("SidebarList: the selection is emphasized in a focused list of an active window, its title then white") {
    CHECK(SidebarRowLookOf(true, true, true, Appearance::Light).selection == SidebarSelection::Emphasized);
    CHECK(SidebarRowLookOf(true, false, true, Appearance::Light).selection == SidebarSelection::Unemphasized);
    CHECK(SidebarRowLookOf(true, true, false, Appearance::Light).selection == SidebarSelection::Unemphasized);
    CHECK(SidebarRowLookOf(false, true, true, Appearance::Light).selection == SidebarSelection::None);
    CHECK(SidebarRowLookOf(true, true, true, Appearance::Light).title.r == 1.0f);
}

TEST_CASE("SidebarList: the arrows move the selection over the headers, with no wrap, and scroll it into view") {
    std::string chosen = "b";
    const Runtime::Binding<std::string> selection([&] { return chosen; }, [&](std::string id) { chosen = std::move(id); });
    ViewTree tree(SidebarList({{{}, {{"a", "A", "folder"}, {"b", "B", "folder"}}}, {"More", {{"c", "C", "folder"}, {"d", "D", "folder"}}}}, selection));
    tree.Layout({200.0, 100.0}, HostingEnvironment{});
    // What the list says of its rows is where they are: 10 over the first, 13 and 19 for the header.
    CHECK(tree.Graph().Frames().at("c").y == doctest::Approx(10.0 + 64.0 + 32.0));
    Runtime::InputRouter router;
    router.SetList(tree.Graph().Draw(), {});
    CHECK_FALSE(router.KeyEvent(Runtime::Key::Down, Runtime::KeyPhase::Down));   // no focus yet
    REQUIRE(router.FocusList());
    router.KeyEvent(Runtime::Key::Down, Runtime::KeyPhase::Down);
    CHECK(chosen == "c");
    router.KeyEvent(Runtime::Key::Down, Runtime::KeyPhase::Down), router.KeyEvent(Runtime::Key::Down, Runtime::KeyPhase::Down);
    CHECK(chosen == "d");
    const Rect last = tree.Graph().Frames().at("d");
    CHECK(last.y + last.height == doctest::Approx(100.0));
}
