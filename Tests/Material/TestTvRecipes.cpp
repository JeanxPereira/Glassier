// The glass recipes Apple TV draws (Control Center's at rest, under the focus and pressed, the Dock's, the focus border's) against the bytes
// tvOS's own functions write, step by step and whole (Glassier-Evidence\Tools\Glass\TvRecipeCases.py).
#include "Material/Recipe/ClearRecipe.h"
#include "Material/Recipe/DockRecipe.h"
#include <Glassier/Material/FocusBorderRecipe.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/SpecToParameters.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier::Material::Recipe;
namespace fs = std::filesystem;

namespace {

using Bytes = std::vector<std::uint8_t>;

// tvOS's Parameters is the Mac's up to its last record, the contour gradient (Siri's), which has one float more there.
constexpr std::size_t SharedParameters = 2136;
constexpr std::size_t SpecHighlightsAt = 760;

// The Highlights record's bytes between its fields (sub_1DA44BBC8 stores none of them): ClearSpec copies the record off its stack with whatever
// a callee left there, the same with either stack fill, so the mask does not tell them.
constexpr std::pair<std::size_t, std::size_t> HighlightsGaps[] = {{20, 24}, {65, 72}, {82, 88}, {129, 136}, {146, 148}, {177, 180}, {197, 200},
                                                                  {217, 220}, {249, 252}, {269, 272}, {289, 296}, {353, 360}, {370, 376}};

int Differences(const std::string& name, const std::uint8_t* mine, const Bytes& apple, const Bytes& mask) {
    int differ = 0;
    for (std::size_t i = 0; i < apple.size(); ++i)
        if (mask[i] != 0 && mine[i] != apple[i] && ++differ <= 12) std::cout << "  " << name << " differs at " << i << ": " << int(mine[i]) << " / " << int(apple[i]) << "\n";
    return differ;
}

} // namespace

TEST_CASE("The recipes on Apple TV write Apple's bytes") {
    const fs::path dir = AppleResource(fs::path("DesignLibrary") / "TvRecipes");
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: the references' DesignLibrary/TvRecipes is absent\n";
        return;
    }
    int cases = 0;
    for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
        ++cases;
        const std::string name = entry.path().filename().string();
        INFO(name);
        ParametersContext context{};
        alignas(8) std::uint8_t features[64] = {};
        features[16] = 1;
        const Bytes stored = ReadAll(entry.path() / "context.bin");
        REQUIRE(stored.size() >= sizeof context.Bytes);
        std::memcpy(context.Bytes, stored.data(), sizeof context.Bytes);
        const std::uint64_t address = std::bit_cast<std::uintptr_t>(&features[0]);
        std::memcpy(context.Bytes + 256, &address, 8);
        const bool dock = name.starts_with("Dock"), border = name.starts_with("FocusBorder");
        Seams seams;
        std::vector<std::string> stems;
        for (const fs::directory_entry& file : fs::directory_iterator(entry.path()))
            if (const std::string at = file.path().filename().string(); at.ends_with(".mask.bin")) stems.push_back(at.substr(0, at.size() - 9));
        std::ranges::sort(stems);
        CHECK(stems.size() == 7);
        Bytes all, last;
        for (const std::string& stem : stems) {
            const std::string step = stem.substr(3);
            const Bytes in = ReadAll(entry.path() / (stem + ".in.bin")), out = ReadAll(entry.path() / (stem + ".out.bin"));
            Bytes mask = ReadAll(entry.path() / (stem + ".mask.bin"));
            Spec spec{};
            Parameters parameters{};
            const bool toSpec = out.size() == sizeof spec.Bytes;
            if (!toSpec) std::fill(mask.begin() + SharedParameters, mask.end(), std::uint8_t{0});
            if (step == "ClearSpec")
                for (const auto& [from, to] : HighlightsGaps) std::fill(mask.begin() + SpecHighlightsAt + from, mask.begin() + SpecHighlightsAt + to, std::uint8_t{0});
            const bool onSpec = toSpec || step == "SpecToParameters";
            std::memcpy(onSpec ? spec.Bytes : parameters.Bytes, in.data(), std::min(in.size(), onSpec ? sizeof spec.Bytes : sizeof parameters.Bytes));
            if (step == "RegularBase") RegularBase(spec, context, seams);
            else if (step == "ClearSpec") BaseSpec(spec, context, seams), ClearSpecModifier(spec, context, seams);
            else if (step == "IdiomModifier") ControlCenterIdiomModifier(spec, context, seams);
            else if (step == "DockTV") DockRecipeTV(spec, context, seams);
            else if (step == "ClearDiffusionAmount") ClearDiffusionAmount(spec, context, seams);
            else if (step == "ApplyAccessibility") ApplyAccessibility(spec, context, dock, true, true, seams);
            else if (step == "SpecToParameters") CHECK(GlassSpecToParameters(spec, context, parameters));
            else if (step == "FocusBorderModifier") FocusBorderModifier(parameters, context, seams);
            else if (step == "ApplyPostProcessing") ApplyPostProcessing(parameters, context, seams);
            else if (step == "ApplyLegacySubvariant") ApplyLegacySubvariant(parameters, context, seams);
            else if (step == "DisableUncessaryLayers") DisableUncessaryLayers(parameters, context, seams);
            else FAIL("unknown step " << step);
            CHECK_MESSAGE(Differences(name + " " + stem, toSpec ? spec.Bytes : parameters.Bytes, out, mask) == 0, stem);
            if (!toSpec) {
                all.resize(mask.size(), 1);
                for (std::size_t i = 0; i < mask.size(); ++i) all[i] &= mask[i];
                last = out;
            }
        }
        Parameters whole{};
        CHECK((dock ? DockRecipeParameters(context, whole, seams) : border ? FocusBorderRecipeParameters(context, whole, seams) : ClearRecipeParameters(context, true, whole, seams)));
        for (const std::string& seam : seams.Reached) MESSAGE(seam);
        CHECK(Differences(name + " whole", whole.Bytes, last, all) == 0);
    }
    CHECK(cases > 0);
}

TEST_CASE("ResolveGlass: Apple TV's Dock and Control Center reach no seam") {
    for (const GlassVariant variant : {GlassVariant::Dock, GlassVariant::ControlCenter})
        for (const GlassAppearance appearance : {GlassAppearance::Light, GlassAppearance::Dark}) {
            GlassConfiguration configuration;
            configuration.Variant = variant, configuration.Appearance = appearance, configuration.Idiom = GlassIdiomTV;
            configuration.Width = 1820.0, configuration.Height = 230.0;
            const ResolvedGlass glass = ResolveGlass(configuration);
            for (const auto& seam : glass.Seams.Reached) MESSAGE(seam);
            CHECK(glass.Seams.Reached.empty());
        }
}
