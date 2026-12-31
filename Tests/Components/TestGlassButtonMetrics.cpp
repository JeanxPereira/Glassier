// DesignLibrary's macOS glass button metrics (MacGlassButton, 26B131). The flexible padding's lengths are checked against
// Apple's own functions run by `re judge`: Glassier-Evidence\Tools\Glass\GlassButtonCases.py writes the cases into
// GlassierReferences\DesignLibrary\GlassButton\FlexiblePaddingLengths.txt (gitignored); without them that case prints NOT VERIFIED
// and passes.

#include <Glassier/Components/GlassButtonMetrics.h>

#include <doctest/doctest.h>

#include <bit>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier::Components;

namespace {

BorderShape ShapeOfByte(int byte) {
    if (byte == 5) return BorderShape::Capsule;
    if (byte == 6) return BorderShape::Circle;
    return BorderShape::RoundedRectangle;
}

} // namespace

TEST_CASE("GlassButton: the size class of a control size equals Apple's, case by case") {
    const auto path = AppleResource("DesignLibrary/GlassButton/SizeClass.txt");
    if (path.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/GlassButton/SizeClass.txt is absent\n";
        return;
    }
    std::ifstream in(path);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream words(line);
        int controlSize = 0, pre = 0, expected = 0;
        words >> controlSize >> pre >> expected;
        INFO(line);
        CHECK(static_cast<int>(MacSizeClassOf(static_cast<ControlSize>(controlSize), pre != 0)) == expected);
        ++cases;
    }
    CHECK(cases == 10);
}

TEST_CASE("GlassButton: the flexible padding's lengths equal Apple's, case by case") {
    const auto path = AppleResource("DesignLibrary/GlassButton/FlexiblePaddingLengths.txt");
    if (path.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/GlassButton/FlexiblePaddingLengths.txt is absent\n";
        return;
    }
    std::ifstream in(path);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream words(line);
        std::string name, bits;
        int sizeClass = 0, shapeByte = 0;
        words >> name >> sizeClass >> shapeByte >> bits;
        const double expected = std::bit_cast<double>(static_cast<std::uint64_t>(std::stoull(bits, nullptr, 16)));
        const auto sizeClassValue = static_cast<MacSizeClass>(sizeClass);
        const double ours = name == "min" ? GlassButtonMinLength(sizeClassValue, ShapeOfByte(shapeByte))
                                          : GlassButtonIdealLength(sizeClassValue, ShapeOfByte(shapeByte));
        INFO(line);
        CHECK(std::bit_cast<std::uint64_t>(ours) == std::bit_cast<std::uint64_t>(expected));
        ++cases;
    }
    CHECK(cases == 48);
}
