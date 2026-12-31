// The glass behind a Dock tile's icon (Material/Recipe/AppIconsRecipe.h) against the bytes Apple's functions write
// (Glassier-Evidence\Tools\Glass\AppIconsRecipeCases.py): each step alone on Apple's input, then the recipe whole.
#include "Material/Recipe/AppIconsRecipe.h"
#include <Glassier/Material/GlassRecipe.h>

#include <doctest/doctest.h>

#include <algorithm>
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

namespace {

using Bytes = std::vector<std::uint8_t>;

// ChicletRecipe.Modifier's bucket array in Apple's image (off_1E3F0D2A0).
constexpr std::uint64_t AppleChicletBuckets = 0x1E3F0D2A0;

// A Spec's backdrop scale pointer (bytes 8..15) moved from Apple's address to Glassier's array.
void RebaseBuckets(std::uint8_t* spec) {
    std::uint64_t address;
    std::memcpy(&address, spec + 8, 8);
    if (address != AppleChicletBuckets) return;
    const std::uint64_t ours = std::bit_cast<std::uintptr_t>(ChicletBackdropScaleBuckets());
    std::memcpy(spec + 8, &ours, 8);
}

int Differences(const std::string& what, const std::uint8_t* ours, const Bytes& apple, const Bytes& mask) {
    int count = 0;
    for (std::size_t i = 0; i < apple.size(); ++i)
        if (mask[i] != 0 && ours[i] != apple[i] && ++count <= 40)
            std::cout << "  " << what << " differs at " << i << ": " << int(ours[i]) << " / " << int(apple[i]) << "\n";
    return count;
}

} // namespace

TEST_CASE("AppIconsRecipe writes Apple's bytes") {
    const fs::path dir = AppleResource(fs::path("DesignLibrary") / "AppIconsRecipe");
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: the references' DesignLibrary/AppIconsRecipe is absent\n";
        return;
    }
    int cases = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        const fs::path folder = entry.path();
        if (!fs::exists(folder / "12-DisableUncessaryLayers.out.bin")) continue;
        INFO(folder.filename().string());
        ++cases;
        ParametersContext context{};
        alignas(8) std::uint8_t features[64] = {};
        features[16] = 1;
        const Bytes contextBytes = ReadAll(folder / "context.bin");
        std::memcpy(context.Bytes, contextBytes.data(), sizeof context.Bytes);
        const std::uint64_t address = std::bit_cast<std::uintptr_t>(&features[0]);
        std::memcpy(context.Bytes + 256, &address, 8);
        Seams seams;
        // Each Spec step alone on Apple's input, each that ran for the context.
        using SpecStep = void (*)(Spec&, const ParametersContext&, Seams&);
        const std::pair<const char*, SpecStep> specSteps[] = {
            {"03-ChicletModifier", ChicletModifier},
            {"04-AppIconsMac", AppIconsMac},
            {"05-DiffusionBlur", [](Spec& s, const ParametersContext& c, Seams& m) { DiffusionBlur(s, c, DiffusionBlurStep{{0.5f, 1.0f, 1.0f, 2.0f}, false}, m); }},
            {"07-ChicletIncreasedContrast", ChicletIncreasedContrast}};
        for (const auto& [stem, step] : specSteps) {
            if (!fs::exists(folder / (std::string(stem) + ".in.bin"))) continue;
            Spec spec{};
            std::memcpy(spec.Bytes, ReadAll(folder / (std::string(stem) + ".in.bin")).data(), SpecSize);
            RebaseBuckets(spec.Bytes);
            step(spec, context, seams);
            Bytes apple = ReadAll(folder / (std::string(stem) + ".out.bin"));
            RebaseBuckets(apple.data());
            CHECK_MESSAGE(Differences(folder.filename().string() + " " + stem, spec.Bytes, apple, ReadAll(folder / (std::string(stem) + ".mask.bin"))) == 0, stem);
        }
        CHECK(seams.Reached.empty());
        // The recipe whole.
        Seams whole;
        Parameters result{};
        CHECK(AppIconsRecipeParameters(context, result, whole));
        for (const std::string& seam : whole.Reached) MESSAGE(seam);
        Bytes mask = ReadAll(folder / "12-DisableUncessaryLayers.mask.bin");
        for (const char* step : {"08-SpecToParameters", "10-ApplyPostProcessing", "11-ApplyLegacySubvariant"}) {
            const Bytes other = ReadAll(folder / (std::string(step) + ".mask.bin"));
            for (std::size_t i = 0; i < mask.size(); ++i) mask[i] &= other[i];
        }
        CHECK(Differences(folder.filename().string() + " whole", result.Bytes, ReadAll(folder / "12-DisableUncessaryLayers.out.bin"), mask) == 0);
    }
    std::cout << "AppIconsRecipe: " << cases << " contexts\n";
}

TEST_CASE("An app icon glass resolves through the app icons' recipe, its context as the Dock's configuration makes it") {
    for (const GlassAppearance appearance : {GlassAppearance::Light, GlassAppearance::Dark}) {
        GlassConfiguration configuration;
        configuration.Variant = GlassVariant::AppIcons;
        configuration.Appearance = appearance;
        configuration.Width = configuration.Height = 52.0;
        configuration.Metrics = GlassSizeSmall;
        configuration.Options = GlassOptionBoostWhitePoint;
        ParametersContext context{};
        GlassContext(configuration, context);
        std::uint64_t flags;
        std::memcpy(&flags, context.Bytes + 264, 8);
        CHECK(flags == (0x88183u | 0x400u | 0x2000u));
        CHECK(context.Bytes[280] == GlassBaseAppIcons);
        const fs::path judged = AppleResource(fs::path("DesignLibrary") / "AppIconsRecipe" / (appearance == GlassAppearance::Light ? "TileLight" : "TileDark"));
        if (!judged.empty()) {
            const Bytes apple = ReadAll(judged / "context.bin");
            Bytes ours(context.Bytes, context.Bytes + sizeof context.Bytes);
            std::memset(ours.data() + 256, 0, 8);
            CHECK(std::memcmp(ours.data(), apple.data(), std::min(ours.size(), apple.size())) == 0);
        }
        const ResolvedGlass glass = ResolveGlass(configuration);
        for (const std::string& seam : glass.Seams.Reached) MESSAGE(seam);
        CHECK(glass.Seams.Reached.empty());
    }
}
