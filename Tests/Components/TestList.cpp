#include <doctest/doctest.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/List.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Runtime/Shared.h>

using namespace Glassier;
using namespace Glassier::Components;

namespace {

using Ids = std::set<std::string>;

// Two sections, the first with a header. A row's view is 20 high, "tall" ones 60: with the insets 28 and 68.
struct Two {
    Runtime::Shared<std::vector<std::string>> first{}, second{};
    Runtime::Shared<Ids> chosen{};
    std::shared_ptr<int> described = std::make_shared<int>(0);
    std::shared_ptr<Ids> removed = std::make_shared<Ids>();
    Runtime::Element body() {
        const auto id = [](const std::string& name) { return name; };
        const auto row = [described = described](const std::string& name) {
            ++*described;
            return Shape(ShapeKind::Rectangle, Color{}).Frame(std::nullopt, name.starts_with("tall") ? 60.0 : 20.0);
        };
        return List({Runtime::ForEach(first.Get(), id, row).Section(Shape(ShapeKind::Rectangle, Color{}).Frame(std::nullopt, 10.0).Id("header")), Runtime::ForEach(second.Get(), id, row)},
                    {.selection = Runtime::Binding<Ids>(chosen), .remove = [removed = removed](const Ids& ids) { *removed = ids; }});
    }
};

// In a window 300 by 200.
struct Opened {
    explicit Opened(const Two& list) : graph{Runtime::Element(list)} { Frame(); }
    void Frame() {
        graph.Update(), graph.Layout({300.0, 200.0});
        router.SetList(graph.Draw(), {0.0, 0.0});
    }
    void Send(Runtime::PointerPhase phase, double y, Runtime::KeyModifiers modifiers = {}) { router.Pointer(phase, {50.0, y}, 1, modifiers), Frame(); }
    void Click(double y, Runtime::KeyModifiers modifiers = {}) { Send(Runtime::PointerPhase::Down, y, modifiers), Send(Runtime::PointerPhase::Up, y, modifiers); }
    void Key(Runtime::Key key, Runtime::KeyModifiers modifiers = {}) { router.KeyEvent(key, Runtime::KeyPhase::Down, modifiers), Frame(); }
    // A row's top: its view is 4 below.
    std::optional<double> Top(const std::string& id) {
        const auto frames = graph.Frames();
        const auto at = frames.find(id);
        return at == frames.end() ? std::nullopt : std::optional(at->second.y - 4.0);
    }
    Runtime::Graph graph;
    Runtime::InputRouter router;
};

} // namespace

TEST_CASE("List: a press selects the row under it, whatever the rows' heights, and a header none") {
    Two list{.first = Runtime::Shared(std::vector<std::string>{"a", "tall"}), .second = Runtime::Shared(std::vector<std::string>{"b", "c"})};
    const auto chosen = list.chosen;
    Opened window(list);
    // 10, a header of 28, a of 28, tall of 68, b and c of 28.
    CHECK(window.Top("a") == 38.0);
    CHECK(window.Top("tall") == 66.0);
    CHECK(window.Top("b") == 134.0);
    window.Click(130.0);
    CHECK(*chosen == Ids{"tall"});
    window.Click(20.0);
    CHECK(*chosen == Ids{"tall"});
    window.Click(140.0, {.control = true});
    CHECK(*chosen == Ids{"b", "tall"});
    window.Click(195.0);   // under the last row
    CHECK(chosen.Get().empty());
    window.Send(Runtime::PointerPhase::Down, 40.0), window.Send(Runtime::PointerPhase::Drag, 140.0), window.Send(Runtime::PointerPhase::Up, 140.0);
    CHECK(*chosen == Ids{"a", "b", "tall"});
}

TEST_CASE("List: the arrows go through every section and bring a row not made yet into view") {
    std::vector<std::string> many;
    for (int i = 0; i < 3000; ++i) many.push_back((i % 3 == 0 ? "tall" : "row") + std::to_string(i));
    Two list{.first = Runtime::Shared(std::vector<std::string>{"a"}), .second = Runtime::Shared(many)};
    const auto chosen = list.chosen;
    const auto described = list.described;
    Opened window(list);
    CHECK(*described < 60);
    window.Click(45.0);
    window.Key(Runtime::Key::Down);
    CHECK(*chosen == Ids{"tall0"});
    window.Key(Runtime::Key::Down, {.control = true});
    CHECK(*chosen == Ids{"row2999"});
    REQUIRE(window.Top("row2999"));
    CHECK(*window.Top("row2999") >= 0.0);
    CHECK(*window.Top("row2999") + 28.0 <= 200.0);
    CHECK(*described < 400);
    window.Key(Runtime::Key::Up, {.control = true});
    CHECK(*chosen == Ids{"a"});
    CHECK(*window.Top("a") >= 0.0);
}

TEST_CASE("List: Delete is told the rows selected, and not without any") {
    Two list{.first = Runtime::Shared(std::vector<std::string>{"a", "b"}), .second = Runtime::Shared(std::vector<std::string>{})};
    const auto removed = list.removed;
    Opened window(list);
    window.Click(195.0);
    window.Key(Runtime::Key::Delete);
    CHECK(removed->empty());
    window.Click(45.0);
    window.Key(Runtime::Key::Delete);
    CHECK(*removed == Ids{"a"});
}

TEST_CASE("List: an outline shows the rows of those open, by the triangle, by the arrows and with Option all of them inside") {
    struct Folder {
        std::string name;
        std::vector<Folder> inside;
    };
    struct Tree {
        Runtime::Shared<Ids> chosen{}, open{};
        Runtime::Element body() {
            const std::vector<Folder> folders = {{"docs", {{"work", {{"report", {}}}}, {"letter", {}}}}, {"music", {}}};
            return List(OutlineItems(folders, [](const Folder& f) { return f.name; }, [](const Folder& f) { return f.inside.empty() ? nullptr : &f.inside; },
                                     [](const Folder&) { return Shape(ShapeKind::Rectangle, Color{}).Frame(20.0, 20.0); }),
                        {.selection = Runtime::Binding<Ids>(chosen), .expanded = Runtime::Binding<Ids>(open)});
        }
    };
    Tree tree;
    const auto chosen = tree.chosen, open = tree.open;
    Runtime::Graph graph{Runtime::Element(tree)};
    Runtime::InputRouter router;
    const auto frame = [&] {
        for (int i = 0; i < 40; ++i) graph.Update(), graph.Layout({300.0, 200.0}), graph.Advance(1.0 / 60.0);
        graph.Update(), graph.Layout({300.0, 200.0}), router.SetList(graph.Draw(), {0.0, 0.0});
    };
    const auto click = [&](double x, double y, Runtime::KeyModifiers held = {}) {
        router.Pointer(Runtime::PointerPhase::Down, {x, y}, 1, held), frame();
        router.Pointer(Runtime::PointerPhase::Up, {x, y}, 1, held), frame();
    };
    const auto key = [&](Runtime::Key pressed, Runtime::KeyModifiers held = {}) { router.KeyEvent(pressed, Runtime::KeyPhase::Down, held), frame(); };
    frame();
    CHECK_FALSE(graph.Frames().contains("work"));
    // The triangle of the first row: 10 of the table's inset and 2 before it, 13 wide; it does not select.
    click(18.0, 24.0);
    CHECK(*open == Ids{"docs"});
    CHECK(chosen.Get().empty());
    REQUIRE(graph.Frames().contains("work"));
    CHECK(graph.Frames().at("work").y == graph.Frames().at("docs").y + 28.0);
    click(100.0, 24.0 + 28.0);
    CHECK(*chosen == Ids{"work"});
    key(Runtime::Key::Right);
    CHECK(*open == Ids{"docs", "work"});
    CHECK(graph.Frames().contains("report"));
    key(Runtime::Key::Left);
    CHECK(*open == Ids{"docs"});
    key(Runtime::Key::Left);   // closed: to the row it is in
    CHECK(*chosen == Ids{"docs"});
    key(Runtime::Key::Left);
    CHECK(open.Get().empty());
    click(18.0, 24.0, {.option = true});
    CHECK(*open == Ids{"docs", "work"});
    click(18.0, 24.0, {.option = true});
    CHECK(open.Get().empty());
}

TEST_CASE("List: a row that may be moved is selected when it is let go, and dragged away is put between two others") {
    struct Moving {
        Runtime::Shared<std::vector<std::string>> names;
        Runtime::Shared<Ids> chosen{};
        Runtime::Element body() {
            const auto row = [](const std::string&) { return Shape(ShapeKind::Rectangle, Color{}).Frame(100.0, 20.0); };
            return List({Runtime::ForEach(names.Get(), [](const std::string& name) { return name; }, row).OnMove([names = names](const std::vector<std::size_t>& from, std::size_t to) mutable {
                            names.Update([&](std::vector<std::string>& all) { Runtime::Move(all, from, to); });
                        })},
                        {.selection = Runtime::Binding<Ids>(chosen)});
        }
    };
    using Phase = Runtime::PointerPhase;
    using Names = std::vector<std::string>;
    Moving list{.names = Runtime::Shared(Names{"a", "b", "c", "d"})};
    const auto names = list.names;
    const auto chosen = list.chosen;
    Runtime::Graph graph{Runtime::Element(list)};
    Runtime::InputRouter router;
    const auto frame = [&] { graph.Update(), graph.Layout({300.0, 200.0}), router.SetList(graph.Draw(), {}); };
    const auto send = [&](Phase phase, Point at, Runtime::KeyModifiers modifiers = {}) { router.Pointer(phase, at, 1, modifiers), frame(); };
    frame();
    // Rows of 28 from 10 on. The first press is past the row's own view.
    send(Phase::Down, {200.0, 50.0});
    CHECK(chosen.Get().empty());
    send(Phase::Move, {200.0, 53.0});
    CHECK_FALSE(router.TakeLift().has_value());
    send(Phase::Up, {200.0, 53.0});
    CHECK(*chosen == Ids{"b"});
    send(Phase::Down, {50.0, 80.0}, {.control = true}), send(Phase::Up, {50.0, 80.0}, {.control = true});
    CHECK(*chosen == Ids{"b", "c"});

    // A row that is not selected goes alone, and leaves the selection as it is.
    const auto lift = [&](Point from) {
        send(Phase::Down, from), send(Phase::Move, {from.x + 5.0, from.y});
        const std::optional<Runtime::DragLift> lifted = router.TakeLift();
        REQUIRE(lifted.has_value());
        const Runtime::Transfer carried = lifted->carries();
        send(Phase::Cancel, from);
        return carried;
    };
    const Runtime::Transfer first = lift({50.0, 20.0});
    CHECK(*chosen == Ids{"b", "c"});
    const std::size_t drawn = graph.Draw().size();
    CHECK(router.Drop(Runtime::DropPhase::Over, {50.0, 20.0}, first) == Runtime::DropOperation::None);   // itself
    CHECK(router.Drop(Runtime::DropPhase::Over, {50.0, 85.0}, first) == Runtime::DropOperation::Move);   // under the middle of "c"
    frame();
    CHECK(graph.Draw().size() == drawn + 2);   // the line and its circle
    CHECK(router.DragOver().has_value());
    router.Drop(Runtime::DropPhase::Leave, {}, first), frame();
    CHECK_FALSE(router.DragOver().has_value());
    CHECK(graph.Draw().size() == drawn);
    CHECK(router.Drop(Runtime::DropPhase::Drop, {50.0, 85.0}, first) == Runtime::DropOperation::Move);
    frame();
    CHECK(*names == Names{"b", "c", "a", "d"});

    // One of those selected takes all of them; past the last row is the end.
    const Runtime::Transfer both = lift({50.0, 20.0});
    CHECK(router.Drop(Runtime::DropPhase::Drop, {50.0, 180.0}, both) == Runtime::DropOperation::Move);
    CHECK(*names == Names{"a", "d", "b", "c"});
}

TEST_CASE("Move: the values go before the one at the place, in their order") {
    const auto moved = [](std::vector<std::size_t> from, std::size_t to) {
        std::vector<int> values = {0, 1, 2, 3, 4};
        Runtime::Move(values, from, to);
        return values;
    };
    CHECK(moved({1}, 0) == std::vector{1, 0, 2, 3, 4});
    CHECK(moved({1}, 1) == std::vector{0, 1, 2, 3, 4});
    CHECK(moved({1}, 2) == std::vector{0, 1, 2, 3, 4});
    CHECK(moved({0, 3}, 2) == std::vector{1, 0, 3, 2, 4});
    CHECK(moved({0, 1}, 5) == std::vector{2, 3, 4, 0, 1});
}

TEST_CASE("Element: a trait stays on the outside of the modifiers around it") {
    struct Key {
        using Value = int;
    };
    const Runtime::Element plain = Shape(ShapeKind::Rectangle, Color{});
    CHECK(plain.TraitOf<Key>() == nullptr);
    const Runtime::Element carried = Runtime::Element(plain).Trait<Key>(3).Padding(4.0).Opacity(0.5).Environment<IsEnabledKey>(false).LayoutPriority(1.0);
    REQUIRE(carried.TraitOf<Key>());
    CHECK(*carried.TraitOf<Key>() == 3);
}
