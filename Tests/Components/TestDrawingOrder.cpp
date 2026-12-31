// The order views are drawn in, headless: the z index, the views that are leaving, and the leaves a hosted view makes of the list.
// Readings: Notes\SwiftUICore\DisplayListUpdater26B131.md.
#include "../../Libraries/Glassier/Components/Hosting/HostedLeaf.h"

#include <Glassier/Components/Button.h>
#include <Glassier/Components/Toolbar.h>

#include <doctest/doctest.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

Element Box(std::string kind) {
    return Leaf({std::move(kind), [](const ProposedSize&) { return Size{10, 10}; }, {}, nullptr});
}

std::string Kinds(const DrawList& list) {
    std::string out;
    for (const DrawItem& item : list) out += item.kind;
    return out;
}

DrawList Drawn(Element root) {
    Graph graph(std::move(root).Environment<LabelMeasureKey>(std::make_shared<FixedMeasure>()).Environment<ButtonStyleKey>(ButtonStyle::GlassStyle()));
    graph.Update();
    graph.Layout({600, 200});
    return graph.Draw();
}

// The kinds of each leaf, a glass button being B.
std::string Leaves(const DrawList& list) {
    std::string out;
    for (const LeafItems& leaf : LeavesOf(list)) {
        for (const std::size_t i : leaf) out += list[i].kind == GlassButtonKind ? "B" : list[i].kind;
        out += ' ';
    }
    return out;
}

struct Raised {
    Element body() { return Box("b").ZIndex(1.0); }
};

std::function<void()> g_swap;

struct Swap {
    State<bool> first = true;
    Element body() {
        g_swap = [this] { first = !*first; };
        std::vector<Element> children{Box("a").Id("a")};
        children.push_back(*first ? Box("b").Id("b") : Box("c").Id("c"));
        children.push_back(Box("d").Id("d"));
        return ZStack({}, std::move(children));
    }
};

} // namespace

TEST_CASE("Drawing order: the z index sorts the views of a container, those of the same one as they are written") {
    CHECK(Kinds(Drawn(ZStack({}, {Box("a").ZIndex(1.0), Box("b"), Box("c").ZIndex(-1.0), Box("d")}))) == "cbda");
}

TEST_CASE("Drawing order: a z index holds in its own container, through modifiers and out of a view's body") {
    CHECK(Kinds(Drawn(ZStack({}, {ZStack({}, {Box("a").ZIndex(5.0), Box("b")}), Box("c")}))) == "bac");
    CHECK(Kinds(Drawn(ZStack({}, {Box("a").ZIndex(1.0).LayoutPriority(1.0).Opacity(0.5), Box("b")}))) == "ba");
    CHECK(Kinds(Drawn(ZStack({}, {Element(Raised{}), Box("a")}))) == "ab");
}

TEST_CASE("Drawing order: a view that leaves goes under the living ones") {
    Graph graph(Swap{});
    graph.Update();
    graph.Layout({100, 100});
    CHECK(Kinds(graph.Draw()) == "abd");
    WithAnimation(Animation::Default(), [] { g_swap(); });
    graph.Update();
    graph.Layout({100, 100});
    CHECK(Kinds(graph.Draw()) == "bacd");
}

TEST_CASE("Drawing order: controls and plain views are leaves in the order of the list") {
    CHECK(Leaves(Drawn(ZStack({}, {Button("One"), Box("a"), Button("Two"), Box("b")}))) == "B a B b ");
}

TEST_CASE("Drawing order: the buttons of a glass container are one leaf over its plain content") {
    CHECK(Leaves(Drawn(HStack({}, Box("x"), GlassEffectContainer(24.0, HStack({}, Button("One"), Box("a"), Button("Two"))), Box("b")))) == "x a BB b ");
}

TEST_CASE("Drawing order: a toolbar group's glass is one leaf under what is on its platter") {
    const DrawList list = ToolbarPlatters(Drawn(Toolbar(ToolbarGroup(Button("One"), Box("a"), Button("Two")))));
    const std::string leaves = Leaves(list);
    INFO(leaves);
    CHECK(leaves.find("B") < leaves.find("a"));
    CHECK(leaves.find("B", leaves.find(' ')) == std::string::npos);
}
