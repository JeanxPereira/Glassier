// The regular glass recipe's steps (DesignLibrary, 26B131) against the bytes Apple's machine code
// wrote for them under `re judge --runtime 1`: the default Spec, then for a capsule in light and in
// dark each step of the chain, run on the bytes the previous Apple step wrote. The cases are under
// GlassierReferences/DesignLibrary/RegularRecipe (gitignored), written by Glassier-Evidence
// Tools/Glass/RegularRecipeCases.py; without them each test prints NOT VERIFIED and fails.
#include <Glassier/Material/RegularRecipe.h>

#include <doctest/doctest.h>

#include <bit>
#include <cstdint>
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

namespace {

std::filesystem::path CasesDir() {
    return AppleResource("DesignLibrary/RegularRecipe/DefaultSpec.bin").parent_path();
}

// The addresses of the bucket arrays in Apple's image (off_1E3F14A90, off_1E3F14AC0).
constexpr std::uint64_t AppleThreeBuckets = 0x1E3F14A90;
constexpr std::uint64_t AppleFourBuckets = 0x1E3F14AC0;

// A Spec's backdrop scale pointer (bytes 8..15) moved from Apple's address to Glassier's array.
void RebaseBuckets(std::uint8_t* spec) {
    std::uint64_t address;
    std::memcpy(&address, spec + 8, 8);
    const std::uint8_t* ours = nullptr;
    if (address == AppleThreeBuckets) ours = BackdropScaleBuckets(false);
    if (address == AppleFourBuckets) ours = BackdropScaleBuckets(true);
    if (ours != nullptr) {
        const std::uint64_t value = std::bit_cast<std::uintptr_t>(ours);
        std::memcpy(spec + 8, &value, 8);
    }
}

// The byte differences under the mask, as "offset: ours / Apple's".
std::vector<std::string> Differences(const std::uint8_t* ours, const std::vector<std::uint8_t>& apple,
                                     const std::vector<std::uint8_t>& mask) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < apple.size(); ++i) {
        if (mask[i] != 0 && ours[i] != apple[i]) {
            out.push_back(std::to_string(i) + ": " + std::to_string(ours[i]) + " / " + std::to_string(apple[i]));
        }
    }
    return out;
}

// The judged contexts: the capsule light and dark, then the clear / tinted preference (Environment field 24, the
// ResolvedDiffusion) as amount(x) for x 0, 0.25, 0.5, 0.75 and 1, and the increased case with flag 0x1000000,
// then Spotlight's window, size large without a shadow.
constexpr const char* kContexts[] = {"CapsuleLight",            "CapsuleDark",             "DiffusionAmount0Light",
                                     "DiffusionAmount0Dark",    "DiffusionAmount025Light", "DiffusionAmount025Dark",
                                     "DiffusionAmount05Light",  "DiffusionAmount075Light", "DiffusionAmount075Dark",
                                     "DiffusionAmount1Light",   "DiffusionAmount1Dark",    "DiffusionAmount0Dark22",
                                     "DiffusionIncreasedLight", "DiffusionIncreasedDark",
                                     "LargeWithoutShadowLight", "LargeWithoutShadowDark"};

struct Case {
    ParametersContext Context{};
    alignas(8) std::uint8_t Features[64] = {};
};

void LoadContext(const std::filesystem::path& folder, Case& c) {
    const std::vector<std::uint8_t> context = ReadAll(folder / "context.bin");
    REQUIRE(context.size() >= sizeof c.Context.Bytes);
    std::memcpy(c.Context.Bytes, context.data(), sizeof c.Context.Bytes);
    const std::vector<std::uint8_t> features = ReadAll(folder / "features.bin");
    REQUIRE(features.size() == 1);
    c.Features[16] = features[0];
    const std::uint64_t address = std::bit_cast<std::uintptr_t>(&c.Features[0]);
    std::memcpy(c.Context.Bytes + 256, &address, 8);
}

void CheckStep(const std::filesystem::path& folder, const std::string& stem, const ParametersContext& context) {
    const std::vector<std::uint8_t> in = ReadAll(folder / (stem + ".in.bin"));
    const std::vector<std::uint8_t> out = ReadAll(folder / (stem + ".out.bin"));
    std::vector<std::uint8_t> mask = ReadAll(folder / (stem + ".mask.bin"));
    REQUIRE(out.size() == mask.size());
    Seams seams;
    std::vector<std::uint8_t> ours;
    const std::string step = stem.substr(3);
    if (step == "SpecToParameters") {
        Spec spec{};
        REQUIRE(in.size() == SpecSize);
        std::memcpy(spec.Bytes, in.data(), SpecSize);
        RebaseBuckets(spec.Bytes);
        Parameters result{};
        CHECK(GlassSpecToParameters(spec, context, result));
        ours.assign(result.Bytes, result.Bytes + ParametersSize);
    } else if (step == "ApplyPostProcessing" || step == "DisableUncessaryLayers") {
        Parameters parameters{};
        REQUIRE(in.size() >= ParametersSize);
        std::memcpy(parameters.Bytes, in.data(), ParametersSize);
        if (step == "ApplyPostProcessing") ApplyPostProcessing(parameters, context, seams);
        else DisableUncessaryLayers(parameters, context, seams);
        ours.assign(parameters.Bytes, parameters.Bytes + ParametersSize);
    } else {
        Spec spec{};
        REQUIRE(in.size() == SpecSize);
        std::memcpy(spec.Bytes, in.data(), SpecSize);
        if (step == "RegularBase") RegularBase(spec, context, seams);
        else if (step == "RegularDiffusionAmount") RegularDiffusionAmount(spec, context, seams);
        else if (step == "ApplyAccessibility") ApplyAccessibility(spec, context, false, true, true, seams);
        else FAIL("unknown step " << step);
        ours.assign(spec.Bytes, spec.Bytes + SpecSize);
        if (step == "RegularBase") {
            // The backdrop scale points at Apple's static array: compare the array, not the address.
            std::uint64_t apple;
            std::memcpy(&apple, out.data() + 8, 8);
            const bool four = apple == AppleFourBuckets;
            CHECK((apple == AppleThreeBuckets || four));
            std::uint64_t mine;
            std::memcpy(&mine, ours.data() + 8, 8);
            CHECK(mine == std::bit_cast<std::uintptr_t>(BackdropScaleBuckets(four)));
            for (std::size_t i = 8; i < 16; ++i) mask[i] = 0;
            // The key and fill heights of the highlights (Spec 760 + 24 and + 88) are constant Spec
            // numbers (kind byte +57 is 0): only their first double is a value. The binary builds them
            // on a frame that earlier calls wrote (addresses of Apple's process, the same for either
            // stack fill), so their bytes 8 ... 56 are that frame's leftovers.
            for (const std::size_t number : {760u + 24u, 760u + 88u})
                for (std::size_t i = number + 8; i < number + 57; ++i) mask[i] = 0;
        }
    }
    CHECK(seams.Reached.empty());
    const std::vector<std::string> differences = Differences(ours.data(), out, mask);
    INFO(folder.filename().string() << " " << stem << ": " << differences.size() << " bytes differ");
    for (std::size_t i = 0; i < differences.size() && i < 64; ++i) std::cout << "  differs at " << differences[i] << "\n";
    CHECK(differences.empty());
}

} // namespace

TEST_CASE("The default Spec is sub_195EF5020's bytes") {
    const std::filesystem::path dir = CasesDir();
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/RegularRecipe is absent\n";
        return;
    }
    const std::vector<std::uint8_t> apple = ReadAll(dir / "DefaultSpec.bin");
    const std::vector<std::uint8_t> mask = ReadAll(dir / "DefaultSpec.mask.bin");
    REQUIRE(apple.size() == SpecSize);
    const std::vector<std::string> differences = Differences(DefaultSpec().Bytes, apple, mask);
    for (std::size_t i = 0; i < differences.size() && i < 64; ++i) std::cout << "  differs at " << differences[i] << "\n";
    CHECK(differences.empty());
}

TEST_CASE("Each regular recipe step writes Apple's bytes for the capsule, light and dark") {
    const std::filesystem::path dir = CasesDir();
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/RegularRecipe is absent\n";
        return;
    }
    for (const char* name : kContexts) {
        const std::filesystem::path folder = dir / name;
        if (!std::filesystem::exists(folder / "05-DisableUncessaryLayers.out.bin")) {
            Unverified() << "NOT VERIFIED: " << name << " has no judged steps\n";
            continue;
        }
        Case c;
        LoadContext(folder, c);
        // The conditions as Apple's witnesses answered them.
        const std::vector<std::uint8_t> json = ReadAll(folder / "conditions.json");
        const std::string conditions(json.begin(), json.end());
        INFO(name);
        CHECK(conditions.find("true") == std::string::npos);
        CHECK_FALSE(TVCondition(c.Context));
        CHECK_FALSE(ReducedTransparencyCondition(c.Context));
        CHECK_FALSE(IncreaseContrastCondition(c.Context));
        CHECK_FALSE(InactiveCondition(1, c.Context));
        for (const char* stem : {"00-RegularBase", "01-RegularDiffusionAmount", "02-ApplyAccessibility", "03-SpecToParameters",
                                 "04-ApplyPostProcessing", "05-DisableUncessaryLayers"}) {
            CheckStep(folder, stem, c.Context);
        }
    }
}

TEST_CASE("The regular recipe chained in Glassier ends in Apple's Parameters") {
    const std::filesystem::path dir = CasesDir();
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/RegularRecipe is absent\n";
        return;
    }
    for (const char* name : kContexts) {
        const std::filesystem::path folder = dir / name;
        if (!std::filesystem::exists(folder / "05-DisableUncessaryLayers.out.bin")) {
            Unverified() << "NOT VERIFIED: " << name << " has no judged steps\n";
            continue;
        }
        Case c;
        LoadContext(folder, c);
        Parameters result{};
        Seams seams;
        CHECK(RegularRecipeParameters(c.Context, result, seams));
        for (const std::string& seam : seams.Reached) INFO(seam);
        const std::vector<std::uint8_t> apple = ReadAll(folder / "05-DisableUncessaryLayers.out.bin");
        const std::vector<std::uint8_t> mask = ReadAll(folder / "05-DisableUncessaryLayers.mask.bin");
        const std::vector<std::uint8_t> parametersMask = ReadAll(folder / "03-SpecToParameters.mask.bin");
        std::vector<std::uint8_t> both(mask.size());
        for (std::size_t i = 0; i < mask.size(); ++i) both[i] = mask[i] & parametersMask[i];
        const std::vector<std::string> differences = Differences(result.Bytes, apple, both);
        INFO(name << ": " << differences.size() << " bytes differ");
        for (std::size_t i = 0; i < differences.size() && i < 64; ++i) std::cout << "  differs at " << differences[i] << "\n";
        CHECK(differences.empty());
    }
}
