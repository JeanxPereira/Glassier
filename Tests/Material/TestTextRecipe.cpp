// The glass of a text (Material/Recipe/TextRecipe.h) against the bytes Apple's functions write for it (LegacyFrosted, V2TextDefaults and the
// conversion, run one after the other), and SwiftUI's unit curve that bends its height.
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/TextRecipe.h>
#include <Glassier/Runtime/UnitCurve.h>

#include <doctest/doctest.h>

#include <bit>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier::Material::Recipe;
namespace fs = std::filesystem;

TEST_CASE("TextRecipe writes Apple's bytes") {
    const fs::path dir = AppleResource(fs::path("DesignLibrary") / "TextRecipe");
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: the references' DesignLibrary/TextRecipe is absent\n";
        return;
    }
    int cases = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        const std::string name = entry.path().filename().string();
        ParametersContext context{};
        alignas(8) std::uint8_t features[64] = {};
        features[16] = 1;
        const std::vector<std::uint8_t> bytes = ReadAll(entry.path() / "context.bin");
        std::memcpy(context.Bytes, bytes.data(), sizeof context.Bytes);
        const std::uint64_t address = std::bit_cast<std::uintptr_t>(&features[0]);
        std::memcpy(context.Bytes + 256, &address, 8);
        Seams seams;
        Parameters result{};
        CHECK(TextRecipeParameters(context, result, seams));
        for (const std::string& seam : seams.Reached) MESSAGE(seam);
        const std::vector<std::uint8_t> apple = ReadAll(entry.path() / "parameters.bin");
        std::vector<std::uint8_t> mask = ReadAll(entry.path() / "mask.bin");
        REQUIRE(apple.size() == ParametersSize);
        // The highlights' padding (488): after the headroom, the key's last nil byte and the fill's opacity. sub_195EDA928 writes none of it,
        // and the conversion copies what its frame held.
        for (const std::size_t gap : {4u, 124u, 148u})
            for (std::size_t i = gap == 124u ? 1 : 0; i < 4; ++i) mask[488 + gap + i] = 0;
        int count = 0;
        for (std::size_t i = 0; i < apple.size(); ++i)
            if (mask[i] != 0 && result.Bytes[i] != apple[i] && ++count <= 24)
                std::cout << "  " << name << " differs at " << i << ": " << int(result.Bytes[i]) << " / " << int(apple[i]) << "\n";
        CHECK_MESSAGE(count == 0, name);
        ++cases;
    }
    CHECK(cases > 0);
    std::cout << "TextRecipe: " << cases << " contexts\n";
}

TEST_CASE("A text's glass resolves without a seam, dark or light") {
    for (const GlassAppearance appearance : {GlassAppearance::Light, GlassAppearance::Dark}) {
        GlassConfiguration configuration;
        configuration.Variant = GlassVariant::Text;
        configuration.Appearance = appearance;
        configuration.Width = 400.0;
        configuration.Height = 120.0;
        configuration.Metrics = GlassSizeSmall;
        configuration.TextDimensions = GlassTextDimensions{0.7, 0.0, 151.0};
        const ResolvedGlass glass = ResolveGlass(configuration);
        for (const std::string& seam : glass.Seams.Reached) MESSAGE(seam);
        CHECK(glass.Seams.Reached.empty());
    }
}

TEST_CASE("A unit curve starts at 0, ends at 1 and a straight one is its own x") {
    const Glassier::Runtime::UnitCurveBezier bent{0.5, 0.5, 1.0, 0.37}, straight{0.25, 0.25, 0.75, 0.75};
    CHECK(bent.ValueAt(0.0) == 0.0);
    CHECK(bent.ValueAt(1.0) == 1.0);
    for (const double x : {0.125, 0.5, 0.875}) CHECK(straight.ValueAt(x) == doctest::Approx(x).epsilon(1e-6));
}
