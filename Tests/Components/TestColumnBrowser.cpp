#include <Glassier/Components/ColumnBrowser.h>

#include <doctest/doctest.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Runtime/Input.h>
#include "../Support.h"

#include <algorithm>
#include <set>

using namespace Glassier;
using namespace Glassier::Components;
using Ids = std::vector<std::string>;

namespace {

std::vector<BrowserItem> Places() {
    return {{"a", "A", {}, [] { return std::vector<BrowserItem>{{"a1", "A1"}, {"a2", "A2", {}, [] { return std::vector<BrowserItem>{{"deep", "Deep"}}; }}}; }},
            {"b", "B"},
            {"empty", "Empty", {}, [] { return std::vector<BrowserItem>{}; }}};
}

} // namespace

TEST_CASE("ColumnBrowser: Right goes to the first row of what is chosen, and to the next row where that opens no column") {
    CHECK(BrowserForward(Places(), {{}, 0}) == BrowserPlace{{"a"}, 0});
    CHECK(BrowserForward(Places(), {{"a"}, 0}) == BrowserPlace{{"a", "a1"}, 1});
    CHECK(BrowserForward(Places(), {{"a", "a1"}, 1}) == BrowserPlace{{"a", "a2"}, 1});
    CHECK(BrowserForward(Places(), {{"a", "a2"}, 1}) == BrowserPlace{{"a", "a2", "deep"}, 2});
    CHECK(BrowserForward(Places(), {{"a", "a2", "deep"}, 2}) == BrowserPlace{{"a", "a2", "deep"}, 2});
    CHECK(BrowserForward(Places(), {{"empty"}, 0}) == BrowserPlace{{"empty"}, 0});
}

TEST_CASE("ColumnBrowser: Left goes back to the column before, whose row stays chosen") {
    CHECK(BrowserBackward({{"a", "a2", "deep"}, 2}) == BrowserPlace{{"a", "a2"}, 1});
    CHECK(BrowserBackward({{"a"}, 1}) == BrowserPlace{{"a"}, 0});
    CHECK(BrowserBackward({{"a"}, 0}) == BrowserPlace{{"a"}, 0});
}

namespace {

struct Several {
    Runtime::State<Ids> path = Ids{};
    Runtime::State<std::set<std::string>> chosen = std::set<std::string>{};
    std::shared_ptr<std::pair<Ids, std::set<std::string>>> told;
    Runtime::Element body() {
        *told = {*path, *chosen};
        return ColumnBrowser(Places(), path, {.titled = false, .selection = chosen});
    }
};

} // namespace

TEST_CASE("ColumnBrowser: several rows of a column open none, and one of them again is the path's") {
    const auto told = std::make_shared<std::pair<Ids, std::set<std::string>>>();
    Runtime::Graph graph{Runtime::Element(Several{.told = told}).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>())};
    Runtime::InputRouter router;
    Runtime::DrawList list;
    const auto frame = [&] { graph.Update(), graph.Layout({400, 200}), list = graph.Draw(), router.SetList(list, {0.0, 0.0}); };
    const auto press = [&](double y, Runtime::KeyModifiers held = {}) {
        router.Pointer(Runtime::PointerPhase::Down, {40, y}, 1, held), router.Pointer(Runtime::PointerPhase::Up, {40, y}, 1, held);
        frame(), frame();
    };
    frame(), frame();
    press(20);
    CHECK(told->first == Ids{"a"});
    CHECK(told->second == std::set<std::string>{"a"});
    press(45, {.control = true});
    CHECK(told->first.empty());
    CHECK(told->second == std::set<std::string>{"a", "b"});
    press(45);
    CHECK(told->first == Ids{"b"});
    CHECK(told->second == std::set<std::string>{"b"});
}

TEST_CASE("ColumnBrowser: a divider sizes its column, or with Option every one") {
    struct Browser {
        Runtime::State<Ids> path = Ids{"a"};
        Runtime::Element body() { return ColumnBrowser(Places(), path, {.titled = false}); }
    };
    Runtime::Graph graph{Runtime::Element(Browser{}).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>())};
    Runtime::InputRouter router;
    Runtime::DrawList list;
    const auto frame = [&] {
        for (int i = 0; i < 2; ++i) graph.Update(), graph.Layout({900, 200}), list = graph.Draw(), router.SetList(list, {0.0, 0.0});
    };
    // The dividers: where the pointer resizes a column.
    const auto dividers = [&] {
        std::vector<double> found;
        for (const Runtime::DrawItem& item : list)
            if (item.input && item.input->Resizes({1, 1}, {item.frame.width, item.frame.height})) found.push_back(item.frame.x + item.frame.width / 2.0);
        return found;
    };
    const auto drag = [&](double from, double to, Runtime::KeyModifiers held) {
        router.Pointer(Runtime::PointerPhase::Down, {from, 100}, 1, held), frame();
        router.Pointer(Runtime::PointerPhase::Drag, {to, 100}, 1, held), frame();
        router.Pointer(Runtime::PointerPhase::Up, {to, 100}, 1, held), frame();
    };
    frame();
    std::vector<double> at = dividers();
    REQUIRE(at.size() == 2);
    const double first = at[0], second = at[1];
    drag(first, first + 30, {});
    at = dividers();
    CHECK(at[0] == doctest::Approx(first + 30));
    CHECK(at[1] == doctest::Approx(second + 30));
    drag(at[1], at[1] + 21, {.option = true});
    CHECK(dividers()[1] == doctest::Approx(second + 51));
    CHECK(std::abs(2.0 * dividers()[0] - dividers()[1]) <= 2.0);
}

TEST_CASE("ColumnBrowser: a path that is no longer there is followed as far as it goes") {
    CHECK(BrowserForward(Places(), {{"gone"}, 0}) == BrowserPlace{{"a"}, 0});
}
