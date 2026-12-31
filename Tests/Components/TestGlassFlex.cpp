// The interactive glass's flex settings (SwiftUICore 26B131, FlexInteraction.Settings.init(_:size:)): the variant a glass
// button's `.interactive()` leaves (.automatic) picks by the view's size. Checked against Apple's function run by `re judge`:
// Glassier-Evidence\Tools\Glass\GlassButtonCases.py writes GlassierReferences\DesignLibrary\GlassButton\FlexSettings.txt
// (gitignored); without it that case prints NOT VERIFIED and fails.

#include <Glassier/Components/Button.h>
#include <Glassier/Components/GlassFlex.h>

#include <doctest/doctest.h>

#include <array>
#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("GlassFlex: every field against Apple's Settings.init(_:size:)") {
    const auto file = AppleResource("DesignLibrary/GlassButton/FlexSettings.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/GlassButton/FlexSettings.txt is absent\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        int variant = 0;
        Size size;
        fields >> variant >> size.width >> size.height;
        const GlassFlexSettings settings = GlassFlexSettingsOf(static_cast<GlassFlexVariant>(variant), size);
        const auto mine = std::bit_cast<std::array<std::uint64_t, 36>>(settings);
        for (int i = 0; i < 36; ++i) {
            std::string hex;
            fields >> hex;
            INFO(line.substr(0, 24) << " double " << i);
            CHECK(mine[static_cast<std::size_t>(i)] == std::stoull(hex, nullptr, 16));
        }
        ++cases;
    }
    CHECK(cases == 11);
    std::cout << "[GlassFlex] " << cases << " judged settings from " << file.string() << "\n";
}

TEST_CASE("GlassFlex: the glass part of an enabled button carries its flex, a disabled one none") {
    GlassButtonDrawing drawing;
    drawing.label = {28.0, 16.0};
    const Size size{52.0, 24.0};
    std::vector<GlassButtonPart> parts = GlassButtonParts(drawing, size);
    REQUIRE(parts.front().flex.has_value());
    CHECK(parts.front().flex->cursor.liftScalePoints == 2.5);
    drawing.interaction = InteractionState::Disabled;
    parts = GlassButtonParts(drawing, size);
    CHECK_FALSE(parts.front().flex.has_value());
}
