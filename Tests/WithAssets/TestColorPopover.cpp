#include "../../Libraries/Glassier/Components/ColorWell/ColorPopover.h"
#include "../AppleResources.h"
#include "../Unverified.h"

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Runtime/Input.h>

#include <doctest/doctest.h>

#include <filesystem>
#include <optional>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("ColorPopover: a press takes the colour of each cell it goes over and closes as it is let go of") {
    const std::filesystem::path root = AssetFile("");
    if (AssetFile("System/Library/Frameworks/AppKit.framework/Versions/C/Resources/ApplePopover.clr").empty()) {
        Unverified() << "NOT VERIFIED: ApplePopover.clr is absent under Assets; run ExtractApple\n";
        return;
    }
    using Phase = Runtime::PointerPhase;
    for (const bool opacity : {true, false}) {
        std::vector<Color> picked;
        int closed = 0;
        Runtime::Graph graph(ColorPopover({.pick = [&](Color color) { picked.push_back(color); }, .close = [&] { ++closed; }}, opacity).Environment<ControlArtKey>(ControlArt::Of(root)));
        Runtime::InputRouter router;
        const auto frame = [&] { graph.Update(), graph.Layout({244.0, 240.0}), router.SetList(graph.Draw(), {0.0, 0.0}); };
        const auto send = [&](Phase phase, double x, double y) { router.Pointer(phase, {x, y}), frame(); };
        frame();
        CHECK(graph.Layout({244.0, 240.0}).height == 240.0);
        // The grid's first cell is no colour, the next white, and its first row ends in black.
        send(Phase::Down, 14.0 + 9.0, 46.0 + 9.0);
        CHECK(picked.size() == (opacity ? 1u : 0u));
        send(Phase::Drag, 14.0 + 27.0, 46.0 + 9.0);
        REQUIRE_FALSE(picked.empty());
        CHECK(picked.back() == Color{1.0f, 1.0f, 1.0f, 1.0f});
        send(Phase::Drag, 400.0, 46.0 + 9.0);   // past the side: the nearest
        CHECK(picked.back() == Color{0.0f, 0.0f, 0.0f, 1.0f});
        const std::size_t before = picked.size();
        send(Phase::Drag, 14.0 + 9.0, 14.0 + 9.0);   // over the row above
        CHECK(picked.size() == before + 1);
        CHECK(closed == 0);
        send(Phase::Up, 14.0 + 9.0, 14.0 + 9.0);
        CHECK(closed == 1);
        const std::size_t after = picked.size();
        send(Phase::Down, 5.0, 5.0), send(Phase::Up, 5.0, 5.0);   // the margin
        CHECK(picked.size() == after);
        CHECK(closed == 1);
    }
}
