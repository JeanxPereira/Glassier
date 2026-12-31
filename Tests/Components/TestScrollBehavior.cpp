// Where a gesture's momentum ends by a scroll view's behaviour, the view it is at, and what goes by a view's place in it.
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/ViewTree.h>
#include <Glassier/Runtime/ScrollPhysics.h>

#include <doctest/doctest.h>

#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace Glassier;
namespace C = Glassier::Components;
namespace R = Glassier::Runtime;

namespace {

R::ScrollTargetContext Down(double original, double velocity) {
    R::ScrollTargetContext c;
    c.original = {0.0, original}, c.velocity = {0.0, velocity}, c.content = {100.0, 1000.0}, c.container = {100.0, 100.0};
    return c;
}
double Paged(double original, double proposed, double velocity) { return R::ScrollTargetBehavior::Paging().Target({0.0, proposed}, Down(original, velocity)).y; }
double Aligned(double original, double proposed, double velocity, std::optional<R::UnitPoint> anchor = {}) {
    R::ScrollTargetContext c = Down(original, velocity);
    for (int i = 0; i < 25; ++i) c.targets.push_back({std::to_string(i), {0.0, i * 40.0, 100.0, 40.0}});
    return R::ScrollTargetBehavior::ViewAligned(anchor).Target({0.0, proposed}, c).y;
}

// Rows of 40 by 100 with their number for an id.
R::Element Rows(int count) {
    std::vector<R::Element> rows;
    for (int i = 0; i < count; ++i) {
        R::LeafOptions leaf;
        leaf.kind = "Row" + std::to_string(i);
        leaf.sizing = [](const R::ProposedSize&) { return Size{100.0, 40.0}; };
        rows.push_back(R::Element(R::Leaf(std::move(leaf))).Id(std::to_string(i)));
    }
    return R::Element(R::VStack({.spacing = 0.0}, std::move(rows))).ScrollTargetLayout();
}

struct Scrolled {
    std::shared_ptr<C::ScrollModel> model = std::make_shared<C::ScrollModel>();
    std::unique_ptr<C::ViewTree> tree;
    double now = 0.0;
    explicit Scrolled(const std::function<R::Element(R::Element)>& around, R::Element content = Rows(25)) {
        tree = std::make_unique<C::ViewTree>(around(R::Element(C::ScrollContainer{{.model = model}, std::move(content)})));
        Lay();
    }
    void Lay() { tree->Layout({100.0, 100.0}, {}); }
    C::ScrollModel::Targets Targets() {
        return [this](const C::ScrollModel& m, Point about) { return tree->Graph().ScrollTargets(m, about); };
    }
    void Send(R::ScrollPhase phase, double points) {
        R::ScrollEvent event;
        event.phase = phase, event.points = points;
        model->OnScroll(event, now, Targets());
    }
    void Frame() { now += 0.01, model->Step(now, 1.0), tree->Graph().FollowScroll(), model->Tell(Targets()); }
    // A pull up by `points` in ten moves, and what follows of it.
    void Flick(double points) {
        Send(R::ScrollPhase::Began, 0.0);
        for (int i = 0; i < 10; ++i) now += 0.01, Send(R::ScrollPhase::Changed, -points / 10.0);
        Send(R::ScrollPhase::Ended, 0.0);
        for (int i = 0; i < 400; ++i) Frame();
    }
    double OpacityOf(const std::string& kind) const {
        for (const R::DrawItem& item : tree->Graph().Draw())
            if (item.kind == kind) return item.opacity;
        return -1.0;
    }
};

} // namespace

TEST_CASE("Scroll behaviour: a page is the nearest one, the next for a flick that stays on its own, and the ends are left alone") {
    CHECK(Paged(0.0, 160.0, 0.0) == 200.0);
    CHECK(Paged(100.0, 120.0, 50.0) == 200.0);
    CHECK(Paged(100.0, 90.0, -50.0) == 0.0);
    CHECK(Paged(100.0, 120.0, 0.0) == 100.0);
    CHECK(Paged(100.0, 430.0, 5000.0) == 400.0);
    CHECK(Paged(800.0, 900.0, 5000.0) == 900.0);
    CHECK(Paged(100.0, 0.0, -5000.0) == 0.0);
}

TEST_CASE("Scroll behaviour: the view that begins nearest, one on for a flick that stays, by an anchor") {
    CHECK(Aligned(0.0, 95.0, 100.0) == 80.0);
    CHECK(Aligned(80.0, 90.0, 100.0) == 120.0);
    CHECK(Aligned(80.0, 75.0, -100.0) == 40.0);
    CHECK(Aligned(80.0, 90.0, 0.0) == 80.0);
    CHECK(Aligned(0.0, 95.0, 100.0, R::UnitPoint::Center()) == 50.0);
}

TEST_CASE("Momentum: another destination is reached whichever way it is") {
    for (const double to : {30.0, 400.0, 900.0, 100.0}) {
        C::MomentumCalculator m(100.0, 1500.0, 2000.0, 1.0);
        m.Reach(to);
        CHECK(m.DestinationOrigin() == to);
        CHECK(std::abs(m.PositionAfter(m.DurationUntilStop()) - to) <= 1.0);
        CHECK(m.PositionAfter(0.0) == doctest::Approx(to == 100.0 ? to : 100.0));
    }
}

TEST_CASE("Scroll container: a flick ends on a page, on a view, and tells the view it is at") {
    Scrolled pages([](R::Element view) { return std::move(view).ScrollTargetBehavior(R::ScrollTargetBehavior::Paging()); });
    pages.Flick(60.0);
    CHECK(std::fmod(pages.model->Offset(), 100.0) == 0.0);
    CHECK(pages.model->Offset() >= 100.0);

    std::optional<std::string> at;
    std::vector<R::ScrollMotion> phases;
    Scrolled views([&](R::Element view) {
        return std::move(view).ScrollTargetBehavior(R::ScrollTargetBehavior::ViewAligned()).ScrollPosition({[&] { return at; }, [&](std::optional<std::string> id) { at = std::move(id); }})
            .OnScrollPhaseChange([&](R::ScrollMotion, R::ScrollMotion now) { phases.push_back(now); });
    });
    views.Flick(30.0);
    CHECK(std::fmod(views.model->Offset(), 40.0) == 0.0);
    REQUIRE(at.has_value());
    CHECK(std::stod(*at) * 40.0 == views.model->Offset());
    CHECK(phases == std::vector{R::ScrollMotion::Decelerating, R::ScrollMotion::Idle});
}

TEST_CASE("Scroll container: a position that is written is scrolled to, and one the scroll wrote is not") {
    struct Page {
        std::shared_ptr<C::ScrollModel> model;
        R::State<std::optional<std::string>> at = std::optional<std::string>("5");
        std::shared_ptr<std::function<void(std::string)>> go;
        R::Element body() const {
            *go = [at = at](std::string id) { at.Set(std::move(id)); };
            return R::Element(C::ScrollContainer{{.model = model}, Rows(25)}).ScrollPosition(at, R::UnitPoint::Top());
        }
    };
    const auto model = std::make_shared<C::ScrollModel>();
    const auto go = std::make_shared<std::function<void(std::string)>>();
    C::ViewTree tree(R::Element(Page{model, std::optional<std::string>("5"), go}));
    const auto turn = [&] {
        for (int i = 0; i < 3; ++i) tree.Layout({100.0, 100.0}, {});
    };
    turn();
    CHECK(model->Offset() == 200.0);
    (*go)("10"), turn();
    CHECK(model->Offset() == 400.0);
    (*go)("5"), turn();
    CHECK(model->Offset() == 200.0);
}

TEST_CASE("Scroll container: a disabled one leaves the scroll to the one around it and still goes where the program says") {
    Scrolled still([](R::Element view) { return std::move(view).ScrollDisabled(); });
    CHECK_FALSE(still.model->Scrolls(R::Axis::Vertical));
    CHECK(still.model->MoveTo({0.0, 80.0}).y == 80.0);
}

TEST_CASE("Scroll transition: a view comes in by how much of it shows, or at once at the threshold") {
    const auto fades = [](R::ScrollTransitionOptions options) {
        R::LeafOptions leaf;
        leaf.kind = "Fades";
        leaf.sizing = [](const R::ProposedSize&) { return Size{100.0, 40.0}; };
        R::Element row = R::Element(R::Leaf(std::move(leaf))).ScrollTransition([](R::ScrollTransitionPhase phase) { return R::VisualEffect{.opacity = phase == R::ScrollTransitionPhase::Identity ? 1.0 : 0.0}; }, options);
        return R::Element(R::VStack({.spacing = 0.0}, R::Spacer(80.0), std::move(row), R::Spacer(300.0)));
    };
    const auto at = [](Scrolled& s, double offset) { return s.model->SetOffset(offset), s.tree->Graph().FollowScroll(), s.OpacityOf("Fades"); };
    const auto plain = [](R::Element view) { return view; };
    // From 80 to 120 of 100: half of it shows.
    Scrolled by(plain, fades({}));
    CHECK(at(by, 0.0) == doctest::Approx(0.5).epsilon(0.001));
    CHECK(at(by, 20.0) == 1.0);
    CHECK(at(by, 80.0) == 1.0);
    CHECK(at(by, 100.0) == doctest::Approx(0.5).epsilon(0.001));
    CHECK(at(by, 120.0) == 0.0);
    const auto once = R::ScrollTransitionConfiguration::Animated(R::Animation::None());
    Scrolled jumps(plain, fades({once, once}));
    CHECK(at(jumps, 0.0) == 1.0);
    CHECK(at(jumps, 101.0) == 0.0);
}

TEST_CASE("Scroll visibility: told once at first and at each crossing of the threshold") {
    std::vector<bool> told;
    R::LeafOptions leaf;
    leaf.kind = "Seen";
    leaf.sizing = [](const R::ProposedSize&) { return Size{100.0, 40.0}; };
    Scrolled s([](R::Element view) { return view; }, R::Element(R::VStack({.spacing = 0.0}, R::Spacer(90.0), R::Element(R::Leaf(std::move(leaf))).OnScrollVisibilityChange([&](bool visible) { told.push_back(visible); }), R::Spacer(300.0))));
    for (const double offset : {0.0, 5.0, 10.0, 20.0, 100.0, 111.0}) s.model->SetOffset(offset), s.tree->Graph().FollowScroll();
    CHECK(told == std::vector{false, true, false});
}

TEST_CASE("Safe area: a view that ignores it goes up to the top, and lies at the edge it was let over") {
    const auto place = [](R::Element view) {
        C::ViewTree tree(std::move(view).Padding(R::EdgeInsets{20.0, 0.0, 0.0, 0.0}).Environment<R::UnderTopBarKey>(20.0));
        tree.Layout({100.0, 100.0}, {});
        return tree.Graph().Frames().at("it");
    };
    const auto whole = [] { return R::Element(R::Place("it", std::nullopt, std::nullopt)); };
    CHECK(place(whole()).y == 20.0);
    CHECK(place(whole().IgnoresSafeArea()).y == 0.0);
    CHECK(place(whole().IgnoresSafeArea()).height == 100.0);
    CHECK(place(whole().IgnoresSafeArea(R::EdgeSet::Bottom)).y == 20.0);
}

TEST_CASE("Safe area: ignored at one edge, it still holds at the others") {
    const auto side = [] { return R::Element(R::Place("side", 30.0, 100.0)); };
    const auto place = [&](R::Element view) {
        C::ViewTree tree(std::move(view).SafeAreaInset(R::Edge::Leading, side(), 0.0));
        tree.Layout({100.0, 100.0}, {});
        return tree.Graph().Frames().at("it");
    };
    const auto whole = [] { return R::Element(R::Place("it", std::nullopt, std::nullopt)); };
    CHECK(place(whole().IgnoresSafeArea(R::EdgeSet::Top)).x == 30.0);
    CHECK(place(whole().IgnoresSafeArea().IgnoresSafeArea(R::EdgeSet::Top)).x == 0.0);
    CHECK(place(whole().IgnoresSafeArea().IgnoresSafeArea(R::EdgeSet::Top)).width == 100.0);
}
