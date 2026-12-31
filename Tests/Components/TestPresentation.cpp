#include <doctest/doctest.h>

#include <Glassier/Components/Alert.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/Presentation.h>
#include <Glassier/Components/Sheet.h>
#include <Glassier/Components/SheetToolbar.h>

#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace Glassier;

namespace {

struct TintKey {
    using Value = int;
    static Value DefaultValue() { return 0; }
};

Runtime::Element Block(double width, double height) {
    Runtime::LeafOptions leaf;
    leaf.kind = "Block";
    leaf.sizing = [width, height](const Runtime::ProposedSize&) { return Size{width, height}; };
    return Runtime::Leaf(std::move(leaf));
}

struct Reads {
    int* seen;
    Runtime::Element body() {
        *seen = Runtime::Env<TintKey>();
        return Block(1, 1);
    }
};

struct Page {
    std::optional<Runtime::Binding<bool>>* handed;
    int* seen;
    Runtime::State<bool> open = false, there = true;
    Runtime::Element body() {
        *handed = open;
        std::vector<Runtime::Element> rows;
        rows.push_back(Block(40, 20));
        rows.push_back(Block(60, 30).Popover(open, Runtime::Element(Reads{seen}), Runtime::Edge::Trailing).Environment<TintKey>(7));
        return Runtime::VStack({Runtime::HorizontalAlignment::Leading, 10.0}, std::move(rows));
    }
};

Components::AlertContent Asking(std::vector<Components::AlertButton> buttons) {
    Components::AlertContent content;
    content.message = "?", content.buttons = std::move(buttons);
    return content;
}

} // namespace

TEST_CASE("Presentation: the frame is the view's, and what is asked is the binding's value when it was described") {
    std::optional<Runtime::Binding<bool>> open;
    int seen = -1;
    Components::HostingView view(Runtime::Element(Page{&open, &seen}), [](Size) { return Rect{5.0, 7.0, 100.0, 100.0}; });
    view.Layout({200.0, 200.0}, {});
    std::vector<Components::PresentationAt> at = Components::PresentationsOf(view.List(), view.Origin());
    REQUIRE(at.size() == 1);
    CHECK_FALSE(at[0].what->asked);
    CHECK(at[0].frame.x == view.Origin().x);
    CHECK(at[0].frame.y == view.Origin().y + 30.0);
    CHECK(at[0].frame.width == 60.0);
    CHECK(at[0].frame.height == 30.0);
    CHECK(at[0].what->arrow == Runtime::Edge::Trailing);

    const std::uint64_t node = at[0].node;
    open->Set(true);
    CHECK(view.Stale());
    view.Layout({200.0, 200.0}, {});
    at = Components::PresentationsOf(view.List(), view.Origin());
    REQUIRE(at.size() == 1);
    CHECK(at[0].what->asked);
    CHECK(at[0].node == node);
}

TEST_CASE("Presentation: what is presented has the environment of the view it is presented from") {
    std::optional<Runtime::Binding<bool>> open;
    int seen = -1;
    Components::HostingView view(Runtime::Element(Page{&open, &seen}));
    view.Layout({200.0, 200.0}, {});
    const std::vector<Components::PresentationAt> at = Components::PresentationsOf(view.List(), {});
    REQUIRE(at.size() == 1);
    Components::HostingView shown(*at[0].what->content, {}, at[0].what->environment);
    shown.Layout({200.0, 200.0}, {});
    CHECK(seen == 7);
}

TEST_CASE("Alert: a role cancels and takes Return away whatever the title's language") {
    using Role = Components::AlertButtonRole;
    const Components::AlertContent asks = Asking({{"Apagar", {}, Role::Destructive}, {"Cancelar", {}, Role::Cancel}, {"Mais"}});
    CHECK(Components::AlertButtonFor(asks, Runtime::Key::Escape, {}) == std::optional<std::size_t>(1));
    CHECK_FALSE(Components::AlertButtonFor(asks, Runtime::Key::Return, {}));
    CHECK(Components::StackedAlertButtons(asks) == std::vector<std::size_t>{0, 2, 1});
    CHECK(Components::AlertButtonFor(Asking({{"OK"}}), Runtime::Key::Return, {}) == std::optional<std::size_t>(0));
}

TEST_CASE("Sheet: centred on the whole window, hanging from the title bar's line when it would go over it") {
    const Rect small = Components::PlaceSheet({200.0, 100.0}, {480.0, 360.0}, 32.0);
    CHECK(small.x == 140.0);
    CHECK(small.y == 130.0);
    // Centred it would begin 10 points under the top, over the title bar.
    const Rect tall = Components::PlaceSheet({200.0, 340.0}, {480.0, 360.0}, 32.0);
    CHECK(tall.y == 32.0);
    CHECK(tall.height == 340.0);
    CHECK(Components::PlaceSheet({600.0, 100.0}, {480.0, 360.0}, 32.0).x == -60.0);
}

TEST_CASE("Sheet toolbar: the button that cancels is as wide as the one that confirms, a symbol stays narrow, and the others begin at the leading side") {
    const auto button = [](const char* kind, double width) {
        Runtime::LeafOptions leaf;
        leaf.kind = kind;
        leaf.sizing = [width](const Runtime::ProposedSize& p) { return Size{p.width.value_or(width), 24.0}; };
        return Runtime::Leaf(std::move(leaf));
    };
    Runtime::Graph graph(Runtime::Element(Runtime::Spacer()).SheetToolbar({.confirmation = button("confirm", 80.0), .cancellation = button("cancel", 50.0), .items = {button("symbol", 20.0), button("more", 90.0)}}),
                         Runtime::EnvironmentValues());
    graph.Update();
    graph.Layout({400.0, 200.0});
    std::map<std::string, Rect> at;
    for (const Runtime::DrawItem& item : graph.Draw()) at[item.kind] = item.frame;
    CHECK(at["symbol"] == Rect{20.0, 156.0, 36.0, 24.0});
    CHECK(at["more"] == Rect{64.0, 156.0, 90.0, 24.0});
    CHECK(at["cancel"] == Rect{212.0, 156.0, 80.0, 24.0});
    CHECK(at["confirm"] == Rect{300.0, 156.0, 80.0, 24.0});
}
