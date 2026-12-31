// The color matrix of a Parameters.YCC (DesignLibrary sub_195ED180C, 26B131) against Apple's function judged on the same
// YCC, bit for bit. The cases are Glassier-Evidence\Tools\Glass\YCCColorMatrixCases.py's, written into
// GlassierReferences\DesignLibrary\YCCColorMatrix\<Name>.
#include <doctest/doctest.h>

#include <Glassier/Material/GlassRecipe.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Support.h"

using namespace Glassier::Material::Recipe;

namespace {

std::filesystem::path ColorMatrixCasesDir() {
    return AppleResource("DesignLibrary/YCCColorMatrix");
}

} // namespace

TEST_CASE("YCCColorMatrix: judged on 26B131") {
    const std::filesystem::path root = ColorMatrixCasesDir();
    if (root.empty()) {
        MESSAGE("GlassierReferences/DesignLibrary/YCCColorMatrix not found: run YCCColorMatrixCases.py");
        return;
    }
    int cases = 0;
    for (const auto& entry : std::filesystem::directory_iterator(root)) {
        if (!entry.is_directory()) continue;
        const std::string name = entry.path().filename().string();
        const std::vector<std::uint8_t> ycc = ReadAll(entry.path() / "ycc.bin");
        const std::vector<std::uint8_t> expected = ReadAll(entry.path() / "expected.bin");
        REQUIRE(ycc.size() == 72);
        REQUIRE(expected.size() == 80);
        const RecipeColorMatrix matrix = YCCColorMatrix(ycc.data());
        CHECK_MESSAGE(std::memcmp(matrix.M, expected.data(), 80) == 0, name);
        ++cases;
    }
    CHECK(cases == 11);
}
