// The tint gradient's colour map (Material/Tint/ColorMap) against CA::Render::Gradient::create_color_map (QuartzCore
// 0x18dfa9104, 26B131) run by `re judge --runtime 1` on the same Gradient: every texel's bits and the headroom. The cases
// are Glassier-Evidence Tools/Glass/ColorMapCases.py's, in GlassierReferences/QuartzCore/Tint/ColorMap.txt, one a line: the
// flags, the stop count, the colours, locations and interpolations as hex (- when absent), then `null` or the width, the
// height, the headroom's bits and the 2048 bytes of texels. Without the file the case prints NOT VERIFIED and fails.
#include <Glassier/Material/ColorMap.h>

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier::Material::Tint;

namespace {

std::filesystem::path ColorMapCases()
{
    return AppleResource("QuartzCore/Tint/ColorMap.txt");
}

std::vector<std::uint8_t> Hex(const std::string& text)
{
    std::vector<std::uint8_t> out;
    for (size_t i = 0; i + 1 < text.size(); i += 2) out.push_back(std::uint8_t(std::stoul(text.substr(i, 2), nullptr, 16)));
    return out;
}

template <typename T>
std::vector<T> Values(const std::string& text)
{
    const std::vector<std::uint8_t> bytes = Hex(text);
    std::vector<T> out(bytes.size() / sizeof(T));
    std::memcpy(out.data(), bytes.data(), out.size() * sizeof(T));
    return out;
}

} // namespace

TEST_CASE("CreateColorMap equals Gradient::create_color_map on every judged gradient (26B131)")
{
    const auto file = ColorMapCases();
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/Tint/ColorMap.txt (ColorMapCases.py writes it)\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0, maps = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        std::string flags, count, colors, locations, interpolations, result;
        fields >> flags >> count >> colors >> locations >> interpolations >> result;
        Gradient g;
        g.flags = std::uint32_t(std::stoul(flags, nullptr, 16));
        const std::vector<float> c = Values<float>(colors);
        REQUIRE(c.size() == 5 * std::stoul(count));
        for (size_t i = 0; i < c.size(); i += 5) g.stops.push_back({c[i], c[i + 1], c[i + 2], c[i + 3], c[i + 4]});
        if (locations != "-") g.locations = Values<float>(locations);
        if (interpolations != "-") {
            const std::vector<double> d = Values<double>(interpolations);
            std::vector<std::array<double, 4>> curves;
            for (size_t i = 0; i + 3 < d.size(); i += 4) curves.push_back({d[i], d[i + 1], d[i + 2], d[i + 3]});
            g.interpolations = curves;
        }
        INFO("case " << cases << ": " << line.substr(0, 120));
        const auto map = CreateColorMap(g);
        ++cases;
        if (result == "null") {
            CHECK_FALSE(map.has_value());
            continue;
        }
        std::string height, headroom, texels;
        fields >> height >> headroom >> texels;
        CHECK(result == "256");
        CHECK(height == "1");
        REQUIRE(map.has_value());
        const std::vector<std::uint16_t> expected = Values<std::uint16_t>(texels);
        REQUIRE(expected.size() == 1024);
        int differing = 0, first = -1;
        for (size_t i = 0; i < 1024; ++i)
            if (map->texels[i] != expected[i]) {
                if (first < 0) first = int(i);
                ++differing;
            }
        INFO("first differing half " << first << ": Glassier " << (first >= 0 ? map->texels[size_t(first)] : 0) << ", Apple "
                                     << (first >= 0 ? expected[size_t(first)] : 0));
        CHECK(differing == 0);
        CHECK(std::bit_cast<std::uint32_t>(map->headroom) == Values<std::uint32_t>(headroom).at(0));
        ++maps;
    }
    CHECK(cases >= 30);
    std::cout << "create_color_map: " << cases << " judged gradients, " << maps << " maps\n";
}

TEST_CASE("SdfGradientOf: the flags CASDFGradientEffect's Gradient carries")
{
    const std::vector<GradientStop> white{{1, 1, 1, 1, 0}, {1, 1, 1, 1, 0}, {1, 1, 1, 0, 0}};
    const std::vector<std::array<double, 4>> curves{{0, 0, 1, 1}, {0.60938, 0.00663, 0.47124, 0.99115}};
    const Gradient g = SdfGradientOf(white, std::vector<float>{-1, 0, 10}, curves, true);
    // (32 | 2 | 4 | 0x10) << 8 | 0x13, then set_locations' 0x200 and 0x100 (non-decreasing).
    CHECK(g.flags == 0x3713u);
    CHECK(g.locations.has_value());
    CHECK(g.interpolations->size() == 2);
    const Gradient bare = SdfGradientOf(white, std::nullopt, std::nullopt, false);
    CHECK(bare.flags == 0x2013u);
    CHECK_FALSE(bare.locations.has_value());
    CHECK_FALSE(bare.interpolations.has_value());
    // Fewer interpolations than segments: the rest (0, 0, 1, 1).
    const Gradient one = SdfGradientOf(white, std::vector<float>{0, 2, 1}, std::vector<std::array<double, 4>>{{0.1, 0.2, 0.3, 0.4}}, false);
    CHECK(one.flags == 0x2613u);
    CHECK((*one.interpolations)[1] == std::array<double, 4>{0, 0, 1, 1});
    CHECK_THROWS_AS(SdfGradientOf(white, std::vector<float>{0, 1}, std::nullopt, false), std::invalid_argument);
}

TEST_CASE("EvaluateTimingFunction: the linear curve is the identity, the ends are the ends")
{
    CHECK(EvaluateTimingFunction({0, 0, 1, 1}, 0.25, 1e-5) == doctest::Approx(0.25));
    CHECK(EvaluateTimingFunction({0.60938, 0.00663, 0.47124, 0.99115}, 0.0, 1e-5) == 0.0);
    CHECK(EvaluateTimingFunction({0.60938, 0.00663, 0.47124, 0.99115}, 1.0, 1e-5) == doctest::Approx(1.0));
}
