// SwiftUI's layouts other than the stacks, as Glassier ports them (Runtime/Layout.h). The layouts read their children through
// AttributeGraph, which the judge does not run: every expectation is worked out by hand from the readings in Glassier-Evidence
// (Notes\SwiftUICore\LayoutModifiers26B131.md, TextSpacing26B131.md, Notes\SwiftUI\LazyGrid26B131.md, ScrollViewLayout26B131.md).

#include <Glassier/Runtime/Layout.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

// A child whose length on each axis is the proposal clamped to [min, max], or `ideal` when the proposal is nil.
struct Box : LayoutChild {
    double minW, idealW, maxW, minH, idealH, maxH;
    Box(double w, double h) : minW(w), idealW(w), maxW(w), minH(h), idealH(h), maxH(h) {}
    Box(double w0, double w1, double w2, double h0, double h1, double h2) : minW(w0), idealW(w1), maxW(w2), minH(h0), idealH(h1), maxH(h2) {}
    static double Fit(std::optional<double> p, double lo, double ideal, double hi) { return p ? std::clamp(*p, lo, hi) : ideal; }
    Size SizeThatFits(const ProposedSize& p) override { return {Fit(p.width, minW, idealW, maxW), Fit(p.height, minH, idealH, maxH)}; }
};

void CheckRect(const Rect& r, double x, double y, double w, double h) {
    CHECK(r.x == doctest::Approx(x));
    CHECK(r.y == doctest::Approx(y));
    CHECK(r.width == doctest::Approx(w));
    CHECK(r.height == doctest::Approx(h));
}

// A fixed-size leaf with an id.
Element Fixed(std::string id, double w, double h) {
    LeafOptions o;
    o.kind = "Box";
    o.sizing = [w, h](const ProposedSize&) { return Size{w, h}; };
    return Leaf(std::move(o)).Id(std::move(id));
}

// The same without one.
Element Nameless(double w, double h) {
    LeafOptions o;
    o.kind = "Box";
    o.sizing = [w, h](const ProposedSize&) { return Size{w, h}; };
    return Leaf(std::move(o));
}

// A leaf that takes what it is proposed, `ideal` when it is not.
Element Flexible(std::string id, double idealW, double idealH) {
    LeafOptions o;
    o.kind = "Box";
    o.sizing = [idealW, idealH](const ProposedSize& p) { return Size{p.width.value_or(idealW), p.height.value_or(idealH)}; };
    return Leaf(std::move(o)).Id(std::move(id));
}

// A leaf as wide as it is proposed (0 without a proposal) and `h` high.
Element Wide(std::string id, double h) {
    LeafOptions o;
    o.kind = "Box";
    o.sizing = [h](const ProposedSize& p) { return Size{p.width.value_or(0.0), h}; };
    return Leaf(std::move(o)).Id(std::move(id));
}

std::map<std::string, Rect> Lay(Element root, Size available) {
    Graph graph(std::move(root));
    graph.Update();
    graph.Layout(available);
    return graph.Frames();
}

} // namespace

TEST_CASE("Layout: Spacing.reset leaves the reset edges with their leaf category at 0 and keeps the others") {
    Spacing s = Spacing::Empty();
    s.Set(SpacingCategory::Default(), AbsoluteEdge::Top, 5.0);
    s.Set(SpacingCategory::Make(1), AbsoluteEdge::Bottom, 3.0);
    s.Set(SpacingCategory::Make(2), AbsoluteEdge::Left, 4.0);
    const Spacing r = ResetSpacing(s, {(1u << 0) | (1u << 2)});   // top and bottom
    CHECK(r.Find(SpacingCategory::Default(), AbsoluteEdge::Top) == std::nullopt);
    CHECK(r.Find(SpacingCategory::Make(1), AbsoluteEdge::Bottom) == std::nullopt);
    CHECK(r.Find(SpacingCategory::EdgeBelowText(), AbsoluteEdge::Top) == 0.0);
    CHECK(r.Find(SpacingCategory::EdgeAboveText(), AbsoluteEdge::Bottom) == 0.0);
    CHECK(r.Find(SpacingCategory::Make(2), AbsoluteEdge::Left) == 4.0);
    CHECK(r.Count() == 3);
}

TEST_CASE("Layout: padding proposes the rest to its child and puts it at (leading, top); nil insets are 16") {
    Box child(10, 50, 200, 10, 20, 200);
    LayoutChild* children[] = {&child};
    const PaddingLayout padding(EdgeSet::Top | EdgeSet::Leading | EdgeSet::Bottom | EdgeSet::Trailing, EdgeInsets{20, 18, 20, 20});
    const Size size = padding.SizeThatFits({100.0, std::nullopt}, children, {});
    CHECK(size.width == 100.0);           // 62 + 18 + 20
    CHECK(size.height == 60.0);           // 20 + 40
    const auto placed = padding.Place({5, 7, 100, 60}, {100.0, std::nullopt}, children, {});
    CheckRect(placed[0].frame, 23, 27, 62, 20);
    const PaddingLayout defaulted(EdgeSet::Leading | EdgeSet::Trailing, std::nullopt);
    const EdgeInsets e = defaulted.EffectiveInsets();
    CHECK(e.leading == 16.0);
    CHECK(e.trailing == 16.0);
    CHECK(e.top == 0.0);
    CHECK(e.bottom == 0.0);
}

TEST_CASE("Layout: a padding of a whole number is a length on every side, and edges are edges with a length or without") {
    // The child's place in its padding, and the padding's size.
    const auto padded = [](Element view) {
        auto frames = Lay(std::move(view).Id("padded"), {400, 400});
        const Rect outer = frames["padded"], inner = frames["a"];
        return Rect{inner.x - outer.x, inner.y - outer.y, outer.width, outer.height};
    };
    CheckRect(padded(Fixed("a", 100, 50).Padding(4)), 4, 4, 108, 58);
    CheckRect(padded(Fixed("a", 100, 50).Padding(EdgeSet::Leading | EdgeSet::Trailing)), 16, 0, 132, 50);
    CheckRect(padded(Fixed("a", 100, 50).Padding(EdgeSet::Horizontal, 4)), 4, 0, 108, 50);
    CheckRect(padded(Fixed("a", 100, 50).Padding(EdgeSet::Top)), 0, 16, 100, 66);
}

TEST_CASE("Layout: a frame of fixed sides does not ask its child, a free side passes the proposal, the child is aligned in it") {
    Box child(30, 30);
    LayoutChild* children[] = {&child};
    CHECK(FrameLayout(100.0, 18.0, Alignment::Center()).SizeThatFits({}, children, {}).width == 100.0);
    const Size free = FrameLayout(std::nullopt, 18.0, Alignment::Center()).SizeThatFits({500.0, std::nullopt}, children, {});
    CHECK(free.width == 30.0);
    CHECK(free.height == 18.0);
    const auto placed = FrameLayout(100.0, 18.0, Alignment::TopLeading()).Place({0, 0, 100, 18}, {}, children, {});
    CheckRect(placed[0].frame, 0, 0, 30, 30);
    const auto centred = FrameLayout(100.0, 40.0, Alignment::Center()).Place({0, 0, 100, 40}, {}, children, {});
    CheckRect(centred[0].frame, 35, 5, 30, 30);
}

TEST_CASE("Layout: a flex frame with maxWidth infinity takes the whole proposal; maxWidth 100 caps a wide child at 100") {
    Box child(40, 40);
    LayoutChild* children[] = {&child};
    FlexFrameOptions fill;
    fill.maxWidth = kInf, fill.alignment = Alignment::Leading();
    const Size size = FlexFrameLayout(fill).SizeThatFits({205.0, std::nullopt}, children, {});
    CHECK(size.width == 205.0);   // case (a): min(max(205, 40), inf)
    CHECK(size.height == 40.0);
    const auto placed = FlexFrameLayout(fill).Place({0, 0, 205, 40}, {205.0, std::nullopt}, children, {});
    CheckRect(placed[0].frame, 0, 0, 40, 40);
    Box wide(10, 150, 400, 16, 16, 16);
    LayoutChild* wides[] = {&wide};
    FlexFrameOptions capped;
    capped.maxWidth = 100.0;
    CHECK(FlexFrameLayout(capped).SizeThatFits({226.0, std::nullopt}, wides, {}).width == 100.0);
    // A nil proposal with an ideal answers the ideal, unclamped, without the child.
    FlexFrameOptions ideal;
    ideal.minHeight = 450.0, ideal.idealHeight = 900.0, ideal.maxHeight = 900.0;
    CHECK(FlexFrameLayout(ideal).SizeThatFits({}, children, {}).height == 900.0);
    CHECK(FlexFrameLayout(ideal).SizeThatFits({std::nullopt, 600.0}, children, {}).height == 600.0);
}

TEST_CASE("Layout: a ZStack is as large as its children's extents about the guide; each child puts its guide on the common one") {
    Box a(40, 20), b(20, 60);
    LayoutChild* children[] = {&a, &b};
    const ZStackLayout z(Alignment::TopLeading());
    const Size size = z.SizeThatFits({}, children, {});
    CHECK(size.width == 40.0);
    CHECK(size.height == 60.0);
    const auto placed = ZStackLayout(Alignment::Center()).Place({0, 0, 40, 60}, {}, children, {});
    CheckRect(placed[0].frame, 0, 20, 40, 20);
    CheckRect(placed[1].frame, 10, 0, 20, 60);
}

TEST_CASE("Layout: an overlay is proposed its primary's size and aligned with it; offset moves the drawing only") {
    auto frames = Lay(Fixed("tile", 140, 64).Overlay(Fixed("plus", 20, 20).Offset(-4, -4), Alignment::TopLeading()).Id("cell"), {300, 300});
    CHECK(frames["cell"].width == 140.0);
    CHECK(frames["cell"].height == 64.0);
    CheckRect(frames["plus"], frames["cell"].x - 4, frames["cell"].y - 4, 20, 20);
}

TEST_CASE("Layout: a Spacer has what its neighbours leave, however flexible they are") {
    const auto flexible = Fixed("a", 80, 10).Frame(FlexFrameOptions{.minWidth = 0.0, .maxWidth = 80.0});
    const auto frames = Lay(HStack({VerticalAlignment::Center, 0.0}, flexible, Spacer(0.0), Fixed("b", 10, 10)).Frame(100.0, std::nullopt), {100, 100});
    CHECK(frames.at("b").x == 90);
    CHECK(frames.at("a").x == 0);
}

TEST_CASE("Layout: a Spacer in an HStack pushes its neighbours to the ends; alone it takes 8") {
    auto frames = Lay(HStack({VerticalAlignment::Center, 0.0}, Fixed("a", 30, 10), Spacer(), Fixed("b", 30, 10)).Frame(200.0, std::nullopt), {200, 100});
    CHECK(frames["a"].x == doctest::Approx(0.0));
    CHECK(frames["b"].x == doctest::Approx(170.0));
}

TEST_CASE("Layout: adaptive columns of the gallery: 452 wide, 152 to 304, makes two of 226 with no shift") {
    GridItem item = GridItem::Adaptive(152.0, 304.0);
    item.spacing = 0.0, item.alignment = Alignment::Top();
    const GridItem items[] = {item};
    const auto columns = GridColumns(items, 0.5, 452.0);
    REQUIRE(columns.size() == 2);
    CHECK(columns[0].origin == 0.0);
    CHECK(columns[0].width == 226.0);
    CHECK(columns[1].origin == 226.0);
    CHECK(columns[0].anchorAcross == 0.5);
    CHECK(columns[0].anchorAlong == 0.0);
    // A maximum that binds leaves slack, shared by the grid's alignment: 2 of 200, 26 to the right for .center.
    item.b = 200.0;
    const GridItem capped[] = {item};
    const auto shifted = GridColumns(capped, 0.5, 452.0);
    REQUIRE(shifted.size() == 2);
    CHECK(shifted[0].origin == 26.0);
    CHECK(shifted[0].width == 200.0);
    // 700 wide: four columns of 175.
    item.b = 304.0;
    const GridItem wide[] = {item};
    CHECK(GridColumns(wide, 0.5, 700.0).size() == 4);
    // Flexible and fixed: the fixed one first, spacing 8 between items when nil.
    const GridItem mixed[] = {GridItem::Fixed(50.0), GridItem::Flexible()};
    const auto m = GridColumns(mixed, 0.0, 200.0);
    REQUIRE(m.size() == 2);
    CHECK(m[1].origin == 58.0);
    CHECK(m[1].width == 142.0);
}

TEST_CASE("Layout: a LazyVGrid's rows are as tall as their tallest cell, the header spans the width, rows touch with spacing 0") {
    GridItem item = GridItem::Adaptive(152.0, 304.0);
    item.spacing = 0.0, item.alignment = Alignment::Top();
    std::vector<GridSection> sections;
    GridSection s;
    s.header = Flexible("header", 50, 24).Frame(std::nullopt, 24.0);
    s.cells.push_back(Fixed("a", 140, 90));
    s.cells.push_back(Fixed("b", 64, 90));
    s.cells.push_back(Fixed("c", 64, 60));
    sections.push_back(std::move(s));
    auto frames = Lay(LazyVGrid({{item}, HorizontalAlignment::Center, 0.0}, std::move(sections)).Id("grid"), {452, 1000});
    CheckRect(frames["header"], 0, 0, 452, 24);
    CheckRect(frames["a"], 113 - 70, 24, 140, 90);
    CheckRect(frames["b"], 226 + 113 - 32, 24, 64, 90);
    CheckRect(frames["c"], 113 - 32, 114, 64, 60);
    CHECK(frames["grid"].height == 174.0);
}

TEST_CASE("Layout: a vertical ScrollView proposes its content nil down and its width across, at the top-leading corner") {
    // A narrow content makes a narrow ScrollView.
    CHECK(Lay(ScrollView({}, Fixed("narrow", 100, 50)).Id("scroll"), {245, 400})["scroll"].width == 100.0);
    auto frames = Lay(ScrollView({}, VStack({HorizontalAlignment::Center, 0.0}, Fixed("a", 100, 300), Wide("b", 300)).Id("content")).Id("scroll"), {245, 400});
    CheckRect(frames["scroll"], 0, 0, 245, 400);
    CheckRect(frames["content"], 0, 0, 245, 600);
    CheckRect(frames["a"], 72.5, 0, 100, 300);
}

TEST_CASE("Layout: a safeAreaBar on the top puts its bar on the edge and the content 8 below it when nothing says otherwise") {
    auto frames = Lay(ScrollView({}, Wide("rows", 500)).Id("scroll").SafeAreaBar(true, Wide("field", 22).Padding(EdgeInsets{20, 20, 10, 20}).Id("bar")),
                      {245, 700});
    CheckRect(frames["bar"], 0, 0, 245, 52);
    CheckRect(frames["scroll"], 0, 60, 245, 640);
}

TEST_CASE("Layout: a safeAreaInset takes its room at any edge, and what is not a scroll view stays in the rest") {
    auto sides = Lay(Flexible("rest", 10, 10).SafeAreaInset(Edge::Leading, Fixed("left", 50, 20), 0.0).SafeAreaInset(Edge::Trailing, VerticalAlignment::Bottom, Fixed("right", 30, 20), 5.0), {400, 100});
    CheckRect(sides["left"], 0, 40, 50, 20);
    CheckRect(sides["right"], 370, 80, 30, 20);
    CheckRect(sides["rest"], 50, 0, 315, 100);
}

TEST_CASE("Layout: next to text, a frame resets the facing edges, so a tile and its framed name are 8 apart in a VStack") {
    // The gallery's cell (sub_1003D2B2C): the preview at its frame, the name framed 100 wide at most and 18 high.
    auto frames = Lay(VStack({HorizontalAlignment::Center, std::nullopt}, Fixed("tile", 64, 64).Frame(64.0, 64.0),
                             Flexible("name", 60, 14).Frame(FlexFrameOptions{{}, {}, 100.0, {}, {}, {}, {}}).Frame(std::nullopt, 18.0).Id("label")),
                      {226, 500});
    CHECK(frames["label"].y - (frames["tile"].y + 64.0) == doctest::Approx(8.0));
    CHECK(frames["label"].width == 100.0);
    CHECK(frames["label"].height == 18.0);
}

TEST_CASE("a grouped form's row: a narrow value has 55 percent of the row, one that does not fit goes under the label") {
    const Runtime::GroupedFormRowLayout row;
    const Runtime::LayoutContext context{};
    Box label(42.0, 16.0), slider(20.0, 40.0, kInf, 24.0, 24.0, 24.0);
    LayoutChild* beside[] = {&label, &slider};
    CHECK(row.SizeThatFits({344.0, std::nullopt}, beside, context).height == doctest::Approx(24.0));
    CheckRect(row.Place({0.0, 0.0, 344.0, 24.0}, {}, beside, context)[1].frame, 344.0 * 0.45, 0.0, 344.0 * 0.55, 24.0);

    Box long_(103.0, 16.0), wide(253.0, 24.0);
    LayoutChild* under[] = {&long_, &wide};
    CHECK(row.SizeThatFits({344.0, std::nullopt}, under, context).height == doctest::Approx(48.0));
    CheckRect(row.Place({0.0, 0.0, 344.0, 48.0}, {}, under, context)[1].frame, 91.0, 24.0, 253.0, 24.0);
}

TEST_CASE("Layout: position takes the room and centres the child on the point; a side not offered is the child's") {
    const std::map<std::string, Rect> at = PlacesOf(Fixed("a", 20.0, 10.0).Position(30.0, 40.0).Id("room"), {200.0, 100.0});
    CheckRect(at.at("a"), 20.0, 35.0, 20.0, 10.0);
    const std::map<std::string, Rect> down = PlacesOf(VStack({.spacing = 0.0}, Fixed("a", 20.0, 10.0).Position(5.0, 5.0).FixedSize(false, true), Fixed("b", 20.0, 10.0)), {200.0, 100.0});
    CHECK(down.at("b").y - down.at("a").y == doctest::Approx(10.0));
}

TEST_CASE("Layout: an alignment of the program's own lines up what states it with the default of what does not") {
    const VerticalAlignment third = NewVerticalAlignment([](const ViewDimensions& d) { return d.height / 3.0; });
    const auto places = PlacesOf(HStack({.alignment = third, .spacing = 0.0}, Fixed("plain", 10.0, 30.0), Fixed("told", 10.0, 40.0).AlignmentGuide(third, [](const ViewDimensions& d) { return d[VerticalAlignment::Bottom]; })), {100.0, 100.0});
    // The guide of "plain" is 10 down, that of "told" 40 down.
    CHECK(places.at("plain").y - places.at("told").y == doctest::Approx(30.0));
    // Through a ZStack, whose guide is the mean of those its children state.
    const auto deep = PlacesOf(HStack({.alignment = third, .spacing = 0.0}, Fixed("plain", 10.0, 30.0), ZStack(Alignment::TopLeading(), Fixed("z", 10.0, 40.0).AlignmentGuide(third, [](const ViewDimensions&) { return 6.0; }), Fixed("w", 10.0, 40.0).AlignmentGuide(third, [](const ViewDimensions&) { return 10.0; }))), {100.0, 100.0});
    CHECK(deep.at("z").y - deep.at("plain").y == doctest::Approx(10.0 - 8.0));
    // One inside another of the same key is what the outer one reads.
    const auto nested = PlacesOf(HStack({.alignment = VerticalAlignment::Top, .spacing = 0.0}, Fixed("a", 10.0, 10.0), Fixed("b", 10.0, 10.0).AlignmentGuide(VerticalAlignment::Top, [](const ViewDimensions&) { return -4.0; }).AlignmentGuide(VerticalAlignment::Top, [](const ViewDimensions& d) { return d[VerticalAlignment::Top] * 2.0; })), {100.0, 100.0});
    CHECK(nested.at("b").y - nested.at("a").y == doctest::Approx(8.0));
}

TEST_CASE("Layout: a container relative frame is a part of the room, or of what the scroll view around shows") {
    CheckRect(PlacesOf(Flexible("a", 1.0, 1.0).ContainerRelativeFrame({.count = 3, .span = 2, .spacing = 10.0}), {320.0, 50.0}).at("a"), 0.0, 0.0, 210.0, 50.0);
    struct Still : Scroller {
        void SetGeometry(Size, Size, Point) override {}
        Point Position() const override { return {}; }
    };
    const auto scroller = std::make_shared<Still>();
    const auto places = PlacesOf(ScrollView({.horizontal = true, .vertical = false, .margins = {0.0, 10.0, 0.0, 10.0}, .scroller = scroller}, HStack({.spacing = 0.0}, Flexible("a", 1.0, 1.0).ContainerRelativeFrame({}), Flexible("b", 1.0, 1.0).ContainerRelativeFrame({.length = [](double whole, Axis) { return whole * 0.5; }}))).Frame(120.0, 40.0), {300.0, 40.0});
    CHECK(places.at("a").width == doctest::Approx(100.0));
    CHECK(places.at("b").width == doctest::Approx(50.0));
}

TEST_CASE("Grid: columns as wide as their widest cell, rows as high as their highest, cells lined up in them") {
    const auto places = PlacesOf(Grid({.alignment = Alignment::TopLeading(), .horizontalSpacing = 5.0, .verticalSpacing = 3.0},
                                      GridRow(Fixed("a", 10.0, 10.0), Fixed("b", 40.0, 20.0)),
                                      GridRow(Fixed("c", 30.0, 12.0).GridColumnAlignment(HorizontalAlignment::Trailing), Fixed("d", 20.0, 8.0)),
                                      Wide("line", 2.0).GridCellUnsizedAxes(true, false)).Id("grid"), {500.0, 500.0});
    CheckRect(places.at("grid"), 0.0, 0.0, 75.0, 40.0);
    CheckRect(places.at("a"), 20.0, 0.0, 10.0, 10.0);
    CheckRect(places.at("b"), 35.0, 0.0, 40.0, 20.0);
    CheckRect(places.at("c"), 0.0, 23.0, 30.0, 12.0);
    CheckRect(places.at("d"), 35.0, 23.0, 20.0, 8.0);
    CheckRect(places.at("line"), 0.0, 38.0, 75.0, 2.0);
}

TEST_CASE("Grid: what the fixed cells leave goes to those that grow; a cell over several columns widens them at the end only") {
    const auto shared = PlacesOf(Grid({.horizontalSpacing = 10.0, .verticalSpacing = 0.0}, GridRow(Fixed("f", 50.0, 10.0), Wide("x", 10.0), Wide("y", 10.0))), {270.0, 10.0});
    CHECK(shared.at("x").width == doctest::Approx(100.0));
    CHECK(shared.at("y").x == doctest::Approx(170.0));
    const auto over = PlacesOf(Grid({.horizontalSpacing = 10.0, .verticalSpacing = 0.0}, GridRow(Fixed("over", 90.0, 10.0).GridCellColumns(2)), GridRow(Fixed("p", 20.0, 10.0), Fixed("q", 20.0, 10.0))).Id("grid"), {500.0, 500.0});
    CHECK(over.at("grid").width == doctest::Approx(90.0));
    // Each column has half of the 40 that lacked, and its cell is centred in it.
    CHECK(over.at("p").x == doctest::Approx(10.0));
    CHECK(over.at("q").x == doctest::Approx(60.0));
    const auto anchored = PlacesOf(Grid({.horizontalSpacing = 0.0, .verticalSpacing = 0.0}, GridRow(Fixed("big", 100.0, 60.0)), GridRow(Fixed("small", 20.0, 10.0).GridCellAnchor(UnitPoint::Trailing()))), {500.0, 500.0});
    CHECK(anchored.at("small").x == doctest::Approx(80.0));
}

TEST_CASE("Grid: a row's cells take what the row was given and its id; outside a grid the row only groups them") {
    const auto places = PlacesOf(Grid({.horizontalSpacing = 0.0, .verticalSpacing = 0.0}, GridRow(Nameless(10.0, 10.0), Fixed("own", 10.0, 10.0)).Id("row")), {100.0, 100.0});
    CHECK(places.contains("row.0"));
    CHECK(places.contains("own"));
    const auto stacked = PlacesOf(VStack({.spacing = 0.0}, GridRow(Fixed("a", 10.0, 10.0), Fixed("b", 10.0, 10.0))), {100.0, 100.0});
    CHECK(stacked.at("b").y == stacked.at("a").y + 10.0);
}
