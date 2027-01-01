#include <Glassier/Runtime/Inspect.h>

#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <algorithm>

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

// Words that never wrap: cut when they have less than their width, or as wide as they are in a room that is too narrow.
Element Words(std::string text, double width, bool gives = true) {
    LeafOptions leaf;
    leaf.kind = "Words";
    leaf.sizing = [width, gives](const ProposedSize& p) { return Size{gives ? std::min(width, p.width.value_or(width)) : width, 16.0}; };
    leaf.cuts = [width](Size size) { return size.width < width; };
    leaf.payload = std::make_shared<const std::string>(std::move(text));
    leaf.describe = [](const DrawItem& item, AccessibilityNode& node) { node.role = AccessibilityRole::StaticText, node.label = *static_cast<const std::string*>(item.payload.get()); };
    return Leaf(std::move(leaf));
}

struct Sidebar {
    Element content;
    Element body() const { return content; }
};

struct Laid {
    Graph graph;
    Size size;
    Laid(Element root, Size size) : graph(Sidebar{std::move(root)}), size(size) { graph.Update(), graph.Layout(size); }
    std::vector<LayoutWarning> Warnings() const { return LayoutWarnings(Inspect(graph), size); }
};

const LaidView& Named(const std::vector<LaidView>& views, std::string_view name) { return *std::ranges::find(views, name, &LaidView::name); }

} // namespace

TEST_CASE("Layout warnings: a layout with room for everything has none") {
    CHECK(Laid(HStack({.spacing = 8.0}, Words("Inbox", 40), Words("12", 20)), {200, 40}).Warnings().empty());
}

TEST_CASE("Layout warnings: a text that is cut is told with the program's view it is in, and what it lacks") {
    const std::vector<LayoutWarning> warnings = Laid(HStack({}, Words("Inbox", 90)), {50, 40}).Warnings();
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0].kind == LayoutWarning::Kind::TextCut);
    CHECK(warnings[0].message == "the text is cut: Sidebar > HStack > Words \"Inbox\" takes 90 by 16 in one line and has 50 by 16");
}

TEST_CASE("Layout warnings: what is past the window is told, and what a scroll view may bring into sight is not") {
    const auto tall = [] { return VStack({.spacing = 0.0}, Words("One", 30, false), Words("Two", 30, false), Words("Three", 30, false)); };
    const std::vector<LayoutWarning> warnings = Laid(tall(), {100, 32}).Warnings();
    REQUIRE(warnings.size() == 1);
    CHECK(warnings[0].kind == LayoutWarning::Kind::Outside);
    CHECK(Laid(ScrollView({.scroller = nullptr}, tall()), {100, 32}).Warnings().size() == 1);   // one that nothing moves
}

TEST_CASE("Layout warnings: two children of a stack over each other are told once, layers and moved views never") {
    const auto wide = [](const char* text) { return Words(text, 80, false).Frame({.width = 20}); };
    const std::vector<LayoutWarning> warnings = Laid(HStack({.spacing = 0.0}, wide("One"), wide("Two")), {300, 40}).Warnings();
    REQUIRE(warnings.size() >= 1);
    CHECK(std::ranges::count(warnings, LayoutWarning::Kind::Overlap, &LayoutWarning::kind) == 1);
    CHECK(Laid(ZStack({}, {Words("One", 80), Words("Two", 80)}), {300, 40}).Warnings().empty());
    CHECK(Laid(HStack({.spacing = 0.0}, Words("One", 80), Words("Two", 80).Offset(-40.0, 0.0)), {300, 40}).Warnings().empty());
}

TEST_CASE("Adjust: a stack's spacing, a padding and a frame are another from the next layout on") {
    Laid laid(HStack({.spacing = 8.0}, Words("One", 30), Words("Two", 30)).Padding(10.0).Frame({.width = 120, .height = 60}), {300, 100});
    const auto set = [&](std::string_view name, std::size_t amount, double value) {
        CHECK(Adjust(laid.graph, Named(Inspect(laid.graph), name).node, amount, value));
        laid.graph.Layout(laid.size);
        return Named(Inspect(laid.graph), name);
    };
    CHECK(set("HStack", 0, 20.0).frame.width == 80.0);
    CHECK(set("PaddingLayout", 0, 4.0).frame.width == 88.0);
    const LaidView frame = set("FrameLayout", 1, 90.0);
    CHECK(frame.frame.height == 90.0);
    CHECK(frame.frame.width == 120.0);
    CHECK_FALSE(Adjust(laid.graph, Named(Inspect(laid.graph), "Words").node, 0, 1.0));
}
