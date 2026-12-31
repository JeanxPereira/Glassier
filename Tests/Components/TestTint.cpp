// The accent a view is described and drawn with: its tint's, else its program's, else the system's.
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <vector>

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

constexpr Color kGreen{0.0f, 0.6f, 0.2f, 1.0f}, kRed{0.8f, 0.0f, 0.0f, 1.0f}, kPurple{0.5f, 0.0f, 0.5f, 1.0f};

struct Seen {
    std::shared_ptr<std::vector<Color>> colors;
    Element body() const {
        colors->push_back(Components::AccentColor(Appearance::Light));
        LeafOptions leaf;
        leaf.kind = "Seen", leaf.sizing = [](const ProposedSize&) { return Size{10.0, 10.0}; };
        return Leaf(std::move(leaf));
    }
};

} // namespace

TEST_CASE("Tint: the nearest one is the accent of a view's body and of its leaf as it is drawn, and none gives the program's back") {
    const Color system = Components::AccentColor(Appearance::Light);
    Components::SetProgramAccent(Components::ProgramAccent{kPurple, kPurple});
    const auto colors = std::make_shared<std::vector<Color>>();
    Graph graph(VStack(HorizontalAlignment::Leading, 0.0, Seen{colors}, Element(Seen{colors}).Tint(kRed), Element(Seen{colors}).Tint(std::nullopt)).Tint(kGreen));
    graph.Update(), graph.Layout({100.0, 100.0});
    CHECK(*colors == std::vector<Color>{kGreen, kRed, kPurple});
    const DrawList list = graph.Draw();
    REQUIRE(list.size() == 3);
    const auto drawn = [](const DrawItem& item) {
        const Components::TintScope scope(item.tint);
        return Components::AccentColor(Appearance::Light);
    };
    CHECK(drawn(list[0]) == kGreen);
    CHECK(drawn(list[1]) == kRed);
    CHECK(drawn(list[2]) == kPurple);
    Components::SetProgramAccent(std::nullopt);
    CHECK(drawn(list[2]) == system);
}

TEST_CASE("Tint: a light accent is written over in black, by the control's test and by the menu's, which asks for a lighter one") {
    constexpr Color yellow{1.0f, 0.78f, 0.15f, 1.0f}, teal{0.0f, 210.0f / 255.0f, 224.0f / 255.0f, 1.0f}, white{1.0f, 1.0f, 1.0f, 1.0f};
    CHECK(Components::AutomaticContrast(yellow) == Color{0.0f, 0.0f, 0.0f, 1.0f});
    CHECK(Components::AutomaticContrast(teal) == Color{0.0f, 0.0f, 0.0f, 1.0f});
    CHECK(Components::AutomaticContrast(kGreen) == white);
    CHECK(Components::LitMenuItemColor(yellow) == Components::HierarchicalColor(Components::HierarchicalLevel::Primary, Appearance::Light));
    CHECK(Components::LitMenuItemColor(teal) == white);
}
