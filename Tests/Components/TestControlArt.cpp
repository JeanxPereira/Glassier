// The controls' art through the environment (Components/ControlArt.h): what a control draws of it, and nothing where it cannot be read.
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/ProgressIndicator.h>
#include <Glassier/Components/TabView.h>
#include <Glassier/Components/TableView.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <memory>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("ControlArt: one for each assets root, and null for a root without the catalogs") {
    const auto art = ControlArt::Of("no such root");
    CHECK(art == ControlArt::Of("no such root"));
    CHECK(art != ControlArt::Of("another"));
    CHECK(art->Table(Appearance::Light) == nullptr);
    CHECK(art->DatePicker(Appearance::Dark) == nullptr);
    CHECK(art->Spinner() == nullptr);
    CHECK(art->TabPane() == nullptr);
}

TEST_CASE("ControlArt: a control without it, or whose art was not read, is laid out and draws nothing of it") {
    for (const std::shared_ptr<const ControlArt>& art : {std::shared_ptr<const ControlArt>(), ControlArt::Of("no such root")}) {
        Runtime::Graph graph(Runtime::VStack({}, Table({{"Name", 100}}, {}), Spinner()).Environment<ControlArtKey>(art));
        graph.Update();
        CHECK(graph.Layout({400, 400}).height > 0.0);
        std::vector<ControlOverlay> parts;
        AppendTables(graph.Draw(), {}, parts);
        AppendSpinners(graph.Draw(), {}, std::nullopt, parts);
        CHECK(parts.empty());
    }
}

TEST_CASE("Spinner: art of its own goes before the environment's") {
    const auto own = std::make_shared<const SpinnerArt>();
    Runtime::Graph graph(Spinner(own).Environment<ControlArtKey>(ControlArt::Of("no such root")));
    graph.Update();
    graph.Layout({100, 100});
    const Runtime::DrawList list = graph.Draw();
    REQUIRE(list.size() == 1);
    CHECK(static_cast<const SpinnerDrawing*>(list[0].payload.get())->art == own);
}
