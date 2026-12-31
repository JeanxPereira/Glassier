// GlassCompositeParameters (DesignLibrary sub_195F571E0, 26B131) for a composite of one key of weight
// one, against Apple's function judged on the same inputs, byte for byte. The cases are
// Glassier-Evidence\Tools\Glass\CompositeParametersCases.py's, written into
// GlassierReferences\DesignLibrary\CompositeParameters\<Name>.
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

std::filesystem::path CompositeCasesDir() {
    return AppleResource("DesignLibrary/CompositeParameters");
}

template <typename T>
T Field(const std::vector<std::uint8_t>& bytes, std::size_t at) {
    T value;
    std::memcpy(&value, bytes.data() + at, sizeof value);
    return value;
}

} // namespace

// A refraction whose inner amount is above zero is clamped to zero; one that is then all zero is
// nil; a nil one stays nil.
TEST_CASE("NormalizeGlassCompositeRefraction: clamp and nil") {
    Parameters parameters{};
    const double present[6] = {11.0, 5.0, 16.0, 16.0, -1.0, 0.0};
    std::memcpy(parameters.Bytes + 216, present, 48);
    const float opacity = 0.6f;
    std::memcpy(parameters.Bytes + 264, &opacity, 4);
    NormalizeGlassCompositeRefraction(parameters);
    double inner = 1.0;
    std::memcpy(&inner, parameters.Bytes + 224, 8);
    CHECK(inner == 0.0);
    CHECK(parameters.Bytes[268] == 0);

    Parameters zero{};
    const double clamped[6] = {0.0, 3.0, 0.0, 0.0, 0.0, 0.0};
    std::memcpy(zero.Bytes + 216, clamped, 48);
    NormalizeGlassCompositeRefraction(zero);
    CHECK(zero.Bytes[268] == 1);
    std::memcpy(&inner, zero.Bytes + 224, 8);
    CHECK(inner == 0.0);
}

TEST_CASE("GlassCompositeParameters: judged on 26B131") {
    const std::filesystem::path root = CompositeCasesDir();
    if (root.empty()) {
        MESSAGE("GlassierReferences/DesignLibrary/CompositeParameters not found: run CompositeParametersCases.py");
        return;
    }
    int cases = 0;
    for (const auto& entry : std::filesystem::directory_iterator(root)) {
        if (!entry.is_directory()) continue;
        const std::string name = entry.path().filename().string();
        const std::vector<std::uint8_t> recipe = ReadAll(entry.path() / "parameters.bin");
        const std::vector<std::uint8_t> key = ReadAll(entry.path() / "key.bin");
        const std::vector<std::uint8_t> features = ReadAll(entry.path() / "features.bin");
        const std::vector<std::uint8_t> expected = ReadAll(entry.path() / "expected.bin");
        const std::vector<std::uint8_t> mask = ReadAll(entry.path() / "mask.bin");
        REQUIRE(recipe.size() == ParametersSize);
        REQUIRE(key.size() == 168);
        REQUIRE(features.size() == 48);
        REQUIRE(expected.size() == ResolvedRecipeSize);
        REQUIRE(mask.size() == ResolvedRecipeSize);

        Parameters parameters{};
        std::memcpy(parameters.Bytes, recipe.data(), ParametersSize);
        CompositeKey composite;
        composite.Flags = Field<std::uint64_t>(key, 72);
        composite.Layers = Field<std::uint64_t>(key, 96);
        composite.PlatterOpacity = Field<float>(key, 84);
        composite.ContentEffect = key[88];
        composite.OptimizationLevel = key[81];
        composite.SubvariantTag = key[44];
        composite.ColorScheme = key[160];
        ResolvedRecipe result{};
        Seams seams;
        GlassCompositeParameters(parameters, composite, features.data(), result, seams);
        CHECK(seams.Reached.empty());
        int differing = 0;
        for (std::size_t i = 0; i < ResolvedRecipeSize; ++i)
            if (mask[i] && result.Bytes[i] != expected[i]) {
                if (differing < 8) MESSAGE(name << " differs at " << i);
                ++differing;
            }
        CHECK_MESSAGE(differing == 0, name);
        ++cases;
    }
    CHECK(cases == 6);
}
