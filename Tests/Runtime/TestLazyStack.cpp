#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/ViewTree.h>
#include <Glassier/Runtime/Shared.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace Glassier;
namespace C = Glassier::Components;
namespace R = Glassier::Runtime;

namespace {

R::Element Row(const std::string& id, double height, double width = 100.0) {
    R::LeafOptions leaf;
    leaf.kind = "Row";
    leaf.sizing = [=](const R::ProposedSize&) { return Size{width, height}; };
    return R::Element(R::Leaf(std::move(leaf))).Id(id);
}

// A lazy stack in a scroll container 100 high, described again each time it is laid out, whose rows tell when they are described.
struct Bench {
    std::shared_ptr<C::ScrollModel> model = std::make_shared<C::ScrollModel>();
    std::set<std::size_t> described;
    std::vector<R::LazySection> sections;
    R::LazyVStackOptions options{.spacing = 0.0};
    std::unique_ptr<C::ViewTree> tree;
    Size size{100.0, 100.0};
    double top = 0.0;

    void Lay() {
        R::Element root(C::ScrollContainer{{.model = model}, R::LazyVStack(options, sections)});
        if (tree) tree->Show(std::move(root));
        else tree = std::make_unique<C::ViewTree>(std::move(root));
        C::HostingEnvironment environment;
        environment.safeArea.top = top;
        tree->Layout(size, environment);
    }
    void ScrollTo(double offset) { model->SetOffset(offset), tree->Graph().FollowScroll(); }
    std::map<std::string, Rect> Rows() const {
        std::map<std::string, Rect> out;
        for (const auto& [id, frame] : tree->Graph().Frames()) out[id] = frame;
        return out;
    }
    double Length() const {
        model->SetOffset(1.0e9);
        return model->Offset() + size.height - top;
    }
};

} // namespace

TEST_CASE("Lazy stack: only the rows that show are described, and the others count at the mean") {
    Bench b;
    b.sections = {{.count = 100000, .row = [&](std::size_t i) { return b.described.insert(i), Row("r" + std::to_string(i), 20.0); }}};
    b.Lay();
    CHECK(b.described == std::set<std::size_t>{0, 1, 2, 3, 4});
    CHECK(b.Rows().size() == 5);
    b.described.clear();
    b.ScrollTo(50.0);   // 50 to 150: rows 2 to 7
    CHECK(b.Rows().size() == 6);
    CHECK(b.Rows().at("r2").y == -10.0);
    CHECK(b.Rows().at("r7").y == 90.0);
    b.described.clear();
    b.ScrollTo(1000000.0);   // far: found by the mean, not by walking there
    CHECK(b.described.size() < 10);
    CHECK(b.Rows().at("r50000").y == 0.0);
    b.ScrollTo(999900.0);   // a little back: measured backwards
    CHECK(b.Rows().at("r49995").y == 0.0);
    b.ScrollTo(0.0);
    CHECK(b.Rows().at("r0").y == 0.0);
    CHECK(b.Length() == 2000000.0);
}

TEST_CASE("Lazy stack: without a scroll view every row is there, aligned and spaced") {
    const std::vector<R::LazySection> rows{{.count = 3, .row = [](std::size_t i) { return Row("r" + std::to_string(i), 20.0, 40.0); }}};
    const auto places = R::PlacesOf(R::LazyVStack({.alignment = R::HorizontalAlignment::Trailing, .spacing = 5.0}, rows).Id("stack"), {100.0, 500.0});
    CHECK(places.at("stack").height == 70.0);
    CHECK(places.at("r2").y == 50.0);
    CHECK(places.at("r2").x == 60.0);
}

TEST_CASE("Lazy stack: the length follows what is measured, to the end") {
    Bench b;
    b.sections = {{.count = 200, .row = [](std::size_t i) { return Row("r" + std::to_string(i), i < 10 ? 20.0 : 40.0); }}};
    b.Lay();
    CHECK(b.Length() == 4000.0);
    for (double at = 0.0; at < 8000.0; at += 90.0) b.ScrollTo(at);
    b.ScrollTo(1.0e9);
    b.ScrollTo(1.0e9);
    CHECK(b.Rows().at("r199").y + 40.0 == doctest::Approx(100.0));
}

TEST_CASE("Lazy stack: a pinned header stays under the margin and gives way to the next section") {
    Bench b;
    b.top = 10.0, b.options.pinned.sectionHeaders = true;
    for (int s = 0; s < 3; ++s)
        b.sections.push_back({.header = Row("h" + std::to_string(s), 30.0), .count = 10, .row = [s](std::size_t i) { return Row(std::to_string(s) + "." + std::to_string(i), 20.0); }});
    b.Lay();
    CHECK(b.Rows().at("h0").y == 10.0);
    b.ScrollTo(100.0);
    CHECK(b.Rows().at("h0").y == 10.0);
    CHECK(b.Rows().at("0.4").y == 20.0);
    b.ScrollTo(215.0);   // the section ends 15 under the margin: the header is pushed up
    CHECK(b.Rows().at("h0").y == -5.0);
    CHECK(b.Rows().at("h1").y == 25.0);
    b.ScrollTo(240.0);
    CHECK(b.Rows().at("h1").y == 10.0);
    // Drawn over the rows.
    double last = 0.0;
    for (const R::DrawItem& item : b.tree->Graph().Draw())
        if (item.kind == "Row") last = item.frame.height;
    CHECK(last == 30.0);
}

TEST_CASE("Lazy stack: rows put above what shows leave it where it is") {
    Bench b;
    int added = 0;
    b.sections = {{.count = 100, .row = [&](std::size_t i) { return Row("r" + std::to_string(static_cast<int>(i) - added), 20.0); }}};
    b.Lay();
    b.ScrollTo(500.0);
    REQUIRE(b.Rows().at("r25").y == 0.0);
    added = 3, b.sections[0].count = 103;
    b.Lay();
    CHECK(b.model->Offset() == 560.0);
    CHECK(b.Rows().at("r25").y == 0.0);
}

TEST_CASE("Lazy stack: a horizontal one shows what its scroll view shows from the leading edge on") {
    std::set<std::size_t> described;
    const auto model = std::make_shared<C::ScrollModel>();
    const auto cell = [&](std::size_t i) { return described.insert(i), Row("c" + std::to_string(i), 40.0, 50.0); };
    C::ViewTree tree(R::Element(C::ScrollContainer{{.model = model, .horizontal = true, .vertical = false},
                                                   R::LazyHStack({.alignment = R::VerticalAlignment::Bottom, .spacing = 0.0}, {{.count = 5000, .row = cell}})}));
    tree.Layout({100.0, 80.0}, {});
    CHECK(described == std::set<std::size_t>{0, 1});
    CHECK(tree.Graph().Frames().at("c1").x == 50.0);
    CHECK(tree.Graph().Frames().at("c1").y == 40.0);
    model->SetOffset(5000.0, R::Axis::Horizontal), tree.Graph().FollowScroll();
    CHECK(tree.Graph().Frames().at("c100").x == 0.0);
    CHECK(described.size() < 10);
    model->SetOffset(1.0e9, R::Axis::Horizontal);
    CHECK(model->Offset(R::Axis::Horizontal) == 5000.0 * 50.0 - 100.0);
}

TEST_CASE("Lazy grid: only the rows of cells that show are described, both ways") {
    std::set<std::size_t> described;
    const auto model = std::make_shared<C::ScrollModel>();
    const auto cell = [&](std::size_t i) { return described.insert(i), Row("c" + std::to_string(i), 20.0, 30.0); };
    R::GridItem third = R::GridItem::Flexible();
    third.spacing = 0.0;
    C::ViewTree tree(R::Element(C::ScrollContainer{{.model = model}, R::LazyVGrid({{third, third, third}, R::HorizontalAlignment::Leading, 0.0}, {{.header = Row("h", 10.0), .count = 3000, .row = cell}})}));
    tree.Layout({90.0, 60.0}, {});
    CHECK(tree.Graph().Frames().at("c4").x == 30.0);
    CHECK(tree.Graph().Frames().at("c4").y == 30.0);
    CHECK(tree.Graph().Frames().size() == 10);   // the header and three rows
    described.clear();
    model->SetOffset(10000.0), tree.Graph().FollowScroll();   // far: a row of cells found by the mean
    CHECK(described.size() < 20);
    CHECK(tree.Graph().Frames().at("c1500").x == 0.0);
    const double at = tree.Graph().Frames().at("c1500").y;
    model->SetOffset(9940.0), tree.Graph().FollowScroll();   // backwards, a row at a time
    CHECK(tree.Graph().Frames().at("c1491").y == at);

    const auto across = std::make_shared<C::ScrollModel>();
    C::ViewTree row(R::Element(C::ScrollContainer{{.model = across, .horizontal = true, .vertical = false}, R::LazyHGrid({{third, third}, R::VerticalAlignment::Top, 0.0}, {{.count = 100, .row = cell}})}));
    row.Layout({90.0, 60.0}, {});
    CHECK(row.Graph().Frames().at("c3").x == 30.0);
    CHECK(row.Graph().Frames().at("c3").y == 30.0);
}

TEST_CASE("Lazy stack: a row the data gains comes with its transition, one it loses goes with it, one that scrolls into view does neither") {
    const auto model = std::make_shared<C::ScrollModel>();
    const R::Shared<std::vector<int>> data(std::vector<int>{0, 1, 2, 3, 4, 5, 6, 7, 8, 9});
    struct List {
        std::shared_ptr<C::ScrollModel> model;
        R::Shared<std::vector<int>> data;
        R::Element body() const {
            return R::Element(C::ScrollContainer{{.model = model}, R::LazyVStack({.spacing = 0.0}, {R::ForEach(*data, [](int n) { return n; }, [](int n) { return Row("r" + std::to_string(n), 20.0); })})});
        }
    };
    C::ViewTree tree(R::Element(List{model, data}));
    tree.Layout({100.0, 60.0}, {});
    const auto transitions = [&] {
        std::map<double, std::pair<double, bool>> out;   // by place: the phase value, and whether it goes
        for (const R::DrawItem& item : tree.Graph().Draw())
            if (item.kind == "Row") out[item.frame.y] = {item.phaseValue, item.leaving};
        return out;
    };
    model->SetOffset(20.0), tree.Graph().FollowScroll();
    for (const auto& [y, row] : transitions()) CHECK(row.first == 0.0);
    model->SetOffset(0.0), tree.Graph().FollowScroll();
    R::WithAnimation(R::Animation::Default(), [&] { data.Set({0, 77, 2, 3, 4, 5, 6, 7, 8, 9}); });
    tree.Layout({100.0, 60.0}, {});
    int coming = 0, going = 0;
    for (const R::DrawItem& item : tree.Graph().Draw())
        if (item.kind == "Row") coming += item.phaseValue == -1.0, going += item.leaving;
    CHECK(coming == 1);
    CHECK(going == 1);
}

TEST_CASE("Lazy stack: what comes and goes in its rows by an animation(_:value:) does so with it") {
    const auto model = std::make_shared<C::ScrollModel>();
    const R::Shared<bool> more(false);
    struct List {
        std::shared_ptr<C::ScrollModel> model;
        R::Shared<bool> more;
        R::Element body() const {
            const auto row = [more = more.Get()](int n) {
                std::vector<R::Element> parts{Row("own" + std::to_string(n), 20.0)};
                if (more) parts.push_back(Row("more" + std::to_string(n), 20.0));
                return R::VStack({.spacing = 0.0}, std::move(parts));
            };
            return R::Element(C::ScrollContainer{{.model = model}, R::LazyVStack({.spacing = 0.0}, {R::ForEach(std::vector<int>{0, 1}, [](int n) { return n; }, row)})}).Animation(R::Animation::Linear(1.0), more.Get());
        }
    };
    C::ViewTree tree(R::Element(List{model, more}));
    const auto moving = [&] {
        tree.Layout({100.0, 100.0}, {});
        return std::ranges::count_if(tree.Graph().Draw(), [](const R::DrawItem& item) { return item.kind == "Row" && item.phaseValue != 0.0 && !item.leaving; });
    };
    CHECK(moving() == 0);
    more.Set(true);
    CHECK(moving() == 2);
    tree.Graph().Advance(1.1);
    CHECK(moving() == 0);
    more.Set(false);
    tree.Layout({100.0, 100.0}, {});
    CHECK(std::ranges::count_if(tree.Graph().Draw(), [](const R::DrawItem& item) { return item.leaving; }) == 2);
}

TEST_CASE("ForEach: its views are the container's children, and what follows them keeps its state when they change") {
    std::vector<int> numbers{3, 5};
    int made = 0;
    struct Counted {
        int* made;
        R::State<int> which = 0;
        R::Element body() const {
            if (*which == 0) which = ++*made;
            return Row("last" + std::to_string(*which), 10.0);
        }
    };
    const auto describe = [&] {
        return R::VStack(R::HorizontalAlignment::Leading, 0.0, R::ForEach(numbers, [](int n) { return n; }, [](int n) { return Row("n" + std::to_string(n), n); }), Counted{&made});
    };
    C::ViewTree tree(describe());
    tree.Layout({100.0, 100.0}, {});
    CHECK(tree.Graph().Frames().at("last1").y == 8.0);
    numbers.push_back(7);
    tree.Show(describe());
    tree.Layout({100.0, 100.0}, {});
    CHECK(tree.Graph().Frames().at("last1").y == 15.0);
}
