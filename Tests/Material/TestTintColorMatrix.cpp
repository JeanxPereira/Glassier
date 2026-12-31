// The tint color matrix (DesignLibrary sub_195EBADE8, 26B131) against Apple's function judged on the same inputs, all 80
// bytes of every case. The cases are Glassier-Evidence\Tools\Glass\TintCases.py's, written into
// GlassierReferences\DesignLibrary\Tint\TintColorMatrix.txt, one per line: dark, style, the recipe's value, half and flag,
// the features (null or the state byte), the color's four floats and the platter as bits, then the 80 bytes.
#include <doctest/doctest.h>

#include <Glassier/Material/TintColorMatrix.h>

#include <bit>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier::Material::Recipe;

namespace {

std::filesystem::path TintCasesFile() {
    return AppleResource("DesignLibrary/Tint/TintColorMatrix.txt");
}

float FloatOfHex(const std::string& hex) {
    return std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(hex, nullptr, 16)));
}

} // namespace

TEST_CASE("GlassTintColorMatrix: judged on 26B131") {
    const std::filesystem::path file = TintCasesFile();
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/Tint/TintColorMatrix.txt not found: run TintCases.py\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    int equal = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        std::string dark, style, value, half, flag, features, red, green, blue, opacity, platter, out;
        fields >> dark >> style >> value >> half >> flag >> features >> red >> green >> blue >> opacity >> platter >> out;
        REQUIRE(out.size() == 160);
        const TintRecipe recipe{std::stoull(value, nullptr, 16), static_cast<std::uint16_t>(std::stoul(half, nullptr, 16)),
                                static_cast<std::uint8_t>(std::stoul(flag, nullptr, 16))};
        std::uint8_t object[64] = {};
        const std::uint8_t* featuresObject = nullptr;
        if (features != "null") {
            object[16] = static_cast<std::uint8_t>(std::stoul(features));
            featuresObject = object;
        }
        const ResolvedColor color{FloatOfHex(red), FloatOfHex(green), FloatOfHex(blue), FloatOfHex(opacity)};
        const RecipeColorMatrix matrix = GlassTintColorMatrix(dark == "1", static_cast<std::uint32_t>(std::stoul(style)),
                                                              recipe, featuresObject, color, FloatOfHex(platter));
        std::uint8_t expected[80];
        for (int i = 0; i < 80; ++i)
            expected[i] = static_cast<std::uint8_t>(std::stoul(out.substr(static_cast<std::size_t>(i) * 2, 2), nullptr, 16));
        const bool same = std::memcmp(matrix.M, expected, 80) == 0;
        CHECK_MESSAGE(same, line);
        equal += same ? 1 : 0;
        ++cases;
    }
    MESSAGE(cases, " cases, ", equal, " equal");
    CHECK(cases > 0);
}
