#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/ViewTree.h>
#include <Glassier/Runtime/Input.h>

#include <doctest/doctest.h>

#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <vector>

using namespace Glassier;
namespace C = Glassier::Components;
namespace R = Glassier::Runtime;

namespace {

struct Press : R::InputHandler {
    int* count;
    explicit Press(int* at) : count(at) {}
    void OnPointer(R::PointerPhase phase, Point, Size, int, R::KeyModifiers) override { *count += phase == R::PointerPhase::Down; }
};

// Ten rows of 40 by 100, each a leaf that counts its presses.
R::Element Rows(std::vector<int>& presses) {
    std::vector<R::Element> rows;
    for (std::size_t i = 0; i < 10; ++i) {
        R::LeafOptions leaf;
        leaf.kind = "Row";
        leaf.sizing = [](const R::ProposedSize&) { return Size{100.0, 40.0}; };
        leaf.input = std::make_shared<Press>(&presses[i]);
        rows.push_back(R::Element(R::Leaf(std::move(leaf))).Id("row" + std::to_string(i)));
    }
    return R::VStack({.spacing = 0.0}, std::move(rows));
}

} // namespace

TEST_CASE("Scroll container: the content is drawn, cut and hit where it is scrolled to") {
    std::vector<int> presses(10);
    const auto model = std::make_shared<C::ScrollModel>();
    C::ViewTree tree(R::Element(C::ScrollContainer{{.model = model}, Rows(presses)}));
    C::HostingEnvironment environment;
    environment.safeArea.top = 20.0;
    tree.Layout({100.0, 120.0}, environment);
    CHECK(tree.Graph().Frames().at("row0").y == 20.0);

    model->SetOffset(50.0);
    CHECK(model->Offset() == 50.0);
    CHECK(tree.Graph().Frames().at("row0").y == -30.0);
    CHECK(tree.Graph().Frames().at("row3").y == 90.0);

    R::DrawList rows;
    for (const R::DrawItem& item : tree.Graph().Draw())
        if (item.kind == "Row") rows.push_back(item);
    REQUIRE(rows.size() == 10);
    CHECK(rows[0].clip.has_value());
    CHECK_FALSE(rows[1].clip.has_value());   // 10 to 50, wholly in view: the content goes under the safe area
    CHECK_FALSE(rows[2].clip.has_value());
    CHECK(rows[3].clip.has_value());         // 90 to 130, past the bottom

    R::InputRouter router;
    router.SetList(tree.Graph().Draw(), {});
    router.Pointer(R::PointerPhase::Down, {50.0, 95.0});
    CHECK(presses[3] == 1);
    router.Pointer(R::PointerPhase::Up, {50.0, 95.0});
    router.Pointer(R::PointerPhase::Down, {50.0, 125.0});   // under the row, past what the view shows
    CHECK(presses[3] == 1);

    // Held to the content: 400 less the 100 between the margins.
    model->SetOffset(1000.0);
    CHECK(model->Offset() == 300.0);
}

TEST_CASE("Scroll container: its position outlives a change of its content") {
    std::vector<int> presses(10);
    C::ViewTree tree(R::Element(C::ScrollContainer{{}, Rows(presses)}));
    tree.Layout({100.0, 120.0}, {});
    const std::vector<C::ScrollArea> areas = C::ScrollAreasOf(tree.Graph().Draw(), {});
    REQUIRE(areas.size() == 1);
    areas[0].model->SetOffset(80.0);
    tree.Show(R::Element(C::ScrollContainer{{}, Rows(presses)}));
    tree.Layout({100.0, 200.0}, {});
    CHECK(tree.Graph().Frames().at("row0").y == -80.0);
}

TEST_CASE("ContainerCut: what leaves the container is cut at its bounds, what is inside is left alone, and a clip of its own is narrowed") {
    Runtime::DrawItem item{};
    item.clip = Runtime::DrawClip{{0.0, 0.0, 100.0, 50.0}, 4.0};
    std::vector<Components::ControlOverlay> parts(1);   // another control's, before
    parts[0].frame = {0.0, -100.0, 10.0, 10.0};
    {
        const Components::ContainerCut cut(item, {10.0, 20.0}, parts);
        parts.resize(4);
        parts[1].frame = {20.0, 30.0, 10.0, 10.0};
        parts[2].frame = {20.0, 15.0, 10.0, 10.0};
        parts[3].frame = {20.0, 60.0, 50.0, 20.0}, parts[3].clip = Rect{25.0, 60.0, 20.0, 20.0};
    }
    CHECK_FALSE(parts[0].clip);
    CHECK_FALSE(parts[1].clip);
    REQUIRE(parts[2].clip);
    CHECK(parts[2].clip->y == 20.0);
    CHECK(parts[2].clip->height == 50.0);
    CHECK(parts[2].clipRadius == 4.0);
    REQUIRE(parts[3].clip);
    CHECK(parts[3].clip->x == 25.0);
    CHECK(parts[3].clip->width == 20.0);
    CHECK(parts[3].clip->height == 10.0);
}

TEST_CASE("ContainerCut: a control's glasses take its container with what is drawn on them, and those of a control in none are left whole") {
    Runtime::DrawItem item{};
    std::vector<Components::ControlOverlay> parts;
    std::vector<Components::ControlGlass> glasses;
    const auto append = [&] {
        const Components::ContainerCut cut(item, {10.0, 20.0}, parts, &glasses);
        Components::ControlOverlay label;
        label.frame = {20.0, 15.0, 10.0, 10.0};
        glasses.push_back({{}, label, {label}});
    };
    append();
    item.clip = Runtime::DrawClip{{0.0, 0.0, 100.0, 50.0}, 4.0};
    append();
    CHECK_FALSE(glasses[0].shape.container);
    CHECK_FALSE(glasses[0].over->clip);
    REQUIRE(glasses[1].shape.container);
    CHECK(glasses[1].shape.container->frame.y == 20.0);
    CHECK(glasses[1].shape.container->cornerRadius == 4.0);
    CHECK(glasses[1].over->clip);
    CHECK(glasses[1].above[0].clip);
}

TEST_CASE("Scroll container: one that begins right under a bar goes on behind it, one further down does not") {
    std::vector<int> presses(10);
    const auto model = std::make_shared<C::ScrollModel>();
    const auto areas = [&](double above) {
        R::Element scroll = C::ScrollContainer{{.model = model}, Rows(presses)};
        std::vector<R::Element> column;
        if (above > 0.0) column.push_back(R::HStack({}, R::Spacer()).Frame(std::nullopt, above));
        column.push_back(std::move(scroll));
        C::ViewTree tree(R::VStack({.spacing = 0.0}, std::move(column)).Padding(R::EdgeInsets{20.0, 0.0, 0.0, 0.0}).Environment<R::UnderTopBarKey>(20.0));
        tree.Layout({100.0, 120.0}, C::HostingEnvironment{});
        CHECK(tree.Graph().Frames().at("row0").y == 20.0 + above);   // the content rests below the bar either way
        return C::ScrollAreasOf(tree.Graph().Draw(), {});
    };
    const std::vector<C::ScrollArea> under = areas(0.0), below = areas(30.0);
    REQUIRE(under.size() == 1);
    CHECK(under[0].frame.y == 0.0);
    CHECK(under[0].frame.height == 120.0);
    CHECK(under[0].room.y == 20.0);
    CHECK(under[0].room.height == 100.0);
    REQUIRE(below.size() == 1);
    CHECK(below[0].frame.y == 50.0);
    CHECK(below[0].room.height == 70.0);
}

TEST_CASE("Scroll container: a safeAreaInset leaves the content past it at rest, and the view goes under it at every edge it meets") {
    std::vector<int> presses(10);
    const auto model = std::make_shared<C::ScrollModel>();
    const auto bar = [](double w, double h) { return R::HStack({}, R::Spacer()).Frame(w, h); };
    C::ViewTree tree(R::Element(C::ScrollContainer{{.model = model}, Rows(presses)})
                         .SafeAreaInset(R::Edge::Bottom, bar(100.0, 20.0), 0.0)
                         .SafeAreaInset(R::Edge::Bottom, bar(100.0, 10.0), 0.0)
                         .SafeAreaInset(R::Edge::Leading, bar(30.0, 10.0), 0.0));
    tree.Layout({130.0, 120.0}, C::HostingEnvironment{});
    const std::vector<C::ScrollArea> areas = C::ScrollAreasOf(tree.Graph().Draw(), {});
    REQUIRE(areas.size() == 1);
    CHECK(areas[0].frame.x == 0.0);
    CHECK(areas[0].frame.width == 130.0);
    CHECK(areas[0].frame.height == 120.0);
    CHECK(areas[0].room.x == 30.0);
    CHECK(areas[0].room.height == 90.0);
    CHECK(tree.Graph().Frames().at("row0").x == 30.0);
    model->SetOffset(1000.0);
    CHECK(tree.Graph().Frames().at("row9").y == 50.0);   // the last row ends above both insets
}

TEST_CASE("Scroll container: a view is scrolled to by its id, a row of a lazy stack too when it is far and the rows differ") {
    const auto model = std::make_shared<C::ScrollModel>();
    std::optional<R::ScrollViewProxy> proxy;
    std::vector<int> data(1000);
    for (int i = 0; i < 1000; ++i) data[static_cast<std::size_t>(i)] = i;
    const auto rows = [&] {
        return R::LazyVStack({.spacing = 0.0}, {R::ForEach(data, [](int i) { return i; }, [](int i) { return R::HStack({}, R::Spacer()).Frame(100.0, 10.0 + 7.0 * (i % 4)); })});
    };
    C::ViewTree tree(R::ScrollViewReader([&](const R::ScrollViewProxy& p) { return proxy = p, R::Element(C::ScrollContainer{{.model = model}, rows()}); }));
    const auto pass = [&] { tree.Layout({100.0, 200.0}, C::HostingEnvironment{}); };
    const auto at = [&](const std::string& id) { return tree.Graph().Frames().at(id); };
    pass();

    proxy->ScrollTo("700", R::UnitPoint::Top()), pass();
    CHECK(at("700").y == doctest::Approx(0.0).epsilon(0.5));
    proxy->ScrollTo("703"), pass();   // whole already: nothing moves
    CHECK(at("700").y == doctest::Approx(0.0).epsilon(0.5));
    proxy->ScrollTo("900"), pass();   // past the end of what shows: to its end
    CHECK(at("900").y + at("900").height == doctest::Approx(200.0).epsilon(0.005));
    proxy->ScrollTo("3"), pass();     // before it: to its start
    CHECK(at("3").y == doctest::Approx(0.0).epsilon(0.5));
    proxy->ScrollTo("999", R::UnitPoint::Center()), pass();   // held to the content
    CHECK(at("999").y + at("999").height == doctest::Approx(200.0).epsilon(0.005));
    proxy->ScrollTo("nobody"), pass();
    CHECK(at("999").y + at("999").height == doctest::Approx(200.0).epsilon(0.005));

    // Animated: from where it was, in 0.2 seconds at most, and there in the end.
    const double before = model->Offset();
    R::WithAnimation(R::Animation::Default(), [&] { proxy->ScrollTo("100", R::UnitPoint::Top()); });
    pass();
    CHECK(std::abs(model->Offset() - before) < 40.0);
    double now = 5.0;
    for (int frame = 0; frame < 20; ++frame, now += 1.0 / 60.0) {
        if (model->Step(now, 1.0)) tree.Graph().FollowScroll();
        pass();
    }
    CHECK(at("100").y == doctest::Approx(0.0).epsilon(1.0));
    CHECK_FALSE(model->Moving(now + 10.0));
}

TEST_CASE("Scroll container: a gesture over one that scrolls both ways keeps to the axis it mostly goes along, until it pauses") {
    C::ScrollModel model;
    model.SetAxes(true, true);
    model.SetGeometry({100.0, 100.0}, {1000.0, 1000.0});
    const auto pan = [&](R::ScrollPhase phase, double x, double y, double now) {
        R::ScrollEvent event;
        event.phase = phase, event.pointsX = x, event.points = y;
        model.OnScroll(event, now);
    };
    pan(R::ScrollPhase::Began, 0.0, 0.0, 1.0);
    pan(R::ScrollPhase::Changed, -4.0, -12.0, 1.01);
    CHECK(model.Offset(C::Axis::Horizontal) == 0.0);
    CHECK(model.Offset() == 12.0);
    // Held to the vertical, even by an event that goes across.
    pan(R::ScrollPhase::Changed, -30.0, -1.0, 1.02);
    CHECK(model.Offset(C::Axis::Horizontal) == 0.0);
    CHECK(model.Offset() == 13.0);
    // A pause lets it go.
    pan(R::ScrollPhase::Changed, -30.0, -1.0, 1.70);
    CHECK(model.Offset(C::Axis::Horizontal) == 30.0);
    CHECK(model.Offset() == 13.0);
}

TEST_CASE("Scroll container: a scroll goes to the innermost container under it that has somewhere to go") {
    std::vector<int> presses(10), few(10);
    const auto page = std::make_shared<C::ScrollModel>(), list = std::make_shared<C::ScrollModel>(), strip = std::make_shared<C::ScrollModel>();
    double tall = 100.0;
    auto gives = R::ScrollBounceBehavior::Automatic;
    const auto scrolled = [&](Point at, double across, double down) {
        std::vector<R::Element> column;
        column.push_back(R::Element(C::ScrollContainer{{.model = list}, Rows(presses)}).ScrollBounceBehavior(gives).Frame(100.0, tall));
        column.push_back(R::Element(C::ScrollContainer{{.model = strip, .horizontal = true, .vertical = false}, R::HStack({}, R::Spacer()).Frame(300.0, 40.0)}).Frame(100.0, 40.0));
        column.push_back(Rows(few));
        C::ViewTree tree(R::Element(C::ScrollContainer{{.model = page}, R::VStack({.spacing = 0.0}, std::move(column))}));
        tree.Layout({100.0, 200.0}, C::HostingEnvironment{});
        return C::ScrolledAt(C::ScrollAreasOf(tree.Graph().Draw(), {}), at, across, down);
    };
    CHECK(scrolled({50.0, 50.0}, 0.0, -3.0) == list);
    CHECK(scrolled({50.0, 180.0}, 0.0, -3.0) == page);
    CHECK(scrolled({50.0, 120.0}, -3.0, 0.0) == strip);
    CHECK(scrolled({50.0, 120.0}, 0.0, -3.0) == page);   // the strip does not scroll that way
    CHECK(scrolled({150.0, 50.0}, 0.0, -3.0) == nullptr);
    page->SetOffset(60.0);
    CHECK(scrolled({50.0, 20.0}, 0.0, -3.0) == list);    // what the page leaves of it
    CHECK(scrolled({50.0, 60.0}, 0.0, -3.0) == page);
    page->SetOffset(0.0), tall = 400.0;                  // all of the list shows: the page scrolls
    CHECK(scrolled({50.0, 50.0}, 0.0, -3.0) == page);
    // One whose ends always give takes it however short it is, and with its end out of sight.
    gives = R::ScrollBounceBehavior::Always;
    CHECK(scrolled({50.0, 50.0}, 0.0, -3.0) == list);
}

TEST_CASE("Drag autoscroll: a drag held near an edge scrolls after a wait, more the nearer it is and the longer it lasts") {
    const auto model = std::make_shared<C::ScrollModel>();
    model->SetGeometry({100.0, 400.0}, {100.0, 1000.0});
    const std::vector<C::ScrollArea> areas{{model, {0.0, 50.0, 100.0, 400.0}, {0.0, 50.0, 100.0, 400.0}, {0.0, 50.0, 100.0, 400.0}}};
    C::DragAutoscroll drag;
    CHECK_FALSE(drag.Step(areas, Point{50.0, 250.0}, 0.0));
    CHECK_FALSE(drag.Due().has_value());
    CHECK_FALSE(drag.Step(areas, Point{50.0, 440.0}, 1.0));   // halfway into the last 20
    CHECK(*drag.Due() == doctest::Approx(1.4));
    CHECK_FALSE(drag.Step(areas, Point{50.0, 440.0}, 1.3));
    CHECK(drag.Step(areas, Point{50.0, 440.0}, 1.4));
    CHECK(model->Offset() == 5.0);
    CHECK_FALSE(drag.Step(areas, Point{50.0, 440.0}, 1.42));  // a step each 0.05 s
    CHECK(drag.Step(areas, Point{50.0, 449.0}, 9.5));
    CHECK(model->Offset() == doctest::Approx(5.0 + 76.0));    // eight lines at the most
    // The leading zone is 40 deep; a drag that left the edges waits again.
    CHECK_FALSE(drag.Step(areas, Point{50.0, 250.0}, 10.0));
    CHECK_FALSE(drag.Step(areas, Point{50.0, 60.0}, 11.0));
    CHECK(drag.Step(areas, Point{50.0, 60.0}, 11.5));
    CHECK(model->Offset() == doctest::Approx(81.0 - 8.0));
    model->SetOffset(0.0);
    CHECK_FALSE(drag.Step(areas, Point{50.0, 60.0}, 12.0));   // the end: nothing more waits
    CHECK_FALSE(drag.Due().has_value());
    CHECK_FALSE(drag.Step(areas, std::nullopt, 13.0));
}
