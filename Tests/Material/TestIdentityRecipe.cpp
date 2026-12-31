// The identity glass (26B131): the IdentityRecipe modifier (DesignLibrary sub_195F12AB4) over the regular capsule's
// Parameters, against the bytes Apple's machine code wrote under `re judge --runtime 1` (Glassier-Evidence
// Tools/Glass/IdentityRecipeCases.py, into GlassierReferences/DesignLibrary/IdentityRecipe; its inputs are
// RegularRecipeCases.py's 05-DisableUncessaryLayers.out.bin and context.bin, the context's flags with 0x200). Without
// the cases each test prints NOT VERIFIED and fails. Then the identity option on GlassConfiguration.
#include <Glassier/Material/GlassRecipe.h>
#include "Material/Recipe/IdentityRecipe.h"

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

std::filesystem::path AppleDir(const char* sub) {
    return AppleResource(std::filesystem::path("DesignLibrary") / sub);
}

struct Case {
    ParametersContext Context{};
    alignas(8) std::uint8_t Features[64] = {};
};

// The context as the case script ran it: RegularRecipeCases' context.bin, its features object, flags | 0x200.
void LoadContext(const std::filesystem::path& folder, Case& c) {
    const std::vector<std::uint8_t> context = ReadAll(folder / "context.bin");
    REQUIRE(context.size() >= sizeof c.Context.Bytes);
    std::memcpy(c.Context.Bytes, context.data(), sizeof c.Context.Bytes);
    const std::vector<std::uint8_t> features = ReadAll(folder / "features.bin");
    REQUIRE(features.size() == 1);
    c.Features[16] = features[0];
    const std::uint64_t address = std::bit_cast<std::uintptr_t>(&c.Features[0]);
    std::memcpy(c.Context.Bytes + 256, &address, 8);
    std::uint64_t flags;
    std::memcpy(&flags, c.Context.Bytes + 264, 8);
    flags |= 0x200;
    std::memcpy(c.Context.Bytes + 264, &flags, 8);
}

} // namespace

TEST_CASE("IdentityRecipe modifier: judged on the regular capsule, light and dark, keep 1 and 0") {
    const std::filesystem::path identity = AppleDir("IdentityRecipe");
    const std::filesystem::path regular = AppleDir("RegularRecipe");
    if (identity.empty() || regular.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/IdentityRecipe not found (IdentityRecipeCases.py)\n";
        return;
    }
    int compared = 0;
    for (const char* name : {"CapsuleLight", "CapsuleDark"}) {
        for (const int keep : {1, 0}) {
            const std::string stem = std::string(name) + "-keep" + std::to_string(keep);
            CAPTURE(stem);
            const std::vector<std::uint8_t> out = ReadAll(identity / (stem + ".out.bin"));
            const std::vector<std::uint8_t> mask = ReadAll(identity / (stem + ".mask.bin"));
            REQUIRE(out.size() == ParametersSize);
            REQUIRE(mask.size() == ParametersSize);
            Case c;
            LoadContext(regular / name, c);
            const std::vector<std::uint8_t> in = ReadAll(regular / name / "05-DisableUncessaryLayers.out.bin");
            REQUIRE(in.size() >= ParametersSize);
            Parameters parameters{};
            std::memcpy(parameters.Bytes, in.data(), ParametersSize);
            Seams seams;
            IdentityRecipeModifier(parameters, c.Context, keep == 1, seams);
            CHECK(seams.Reached.empty());
            // The padding after the nil bytes of the highlights' two YCCs' colours (YCC +29..+31, +49..+51, +69..+71; the
            // YCCs at highlights +56 and +176) keeps what Apple's frame held there: not part of the value.
            std::vector<std::uint8_t> padding(ParametersSize, 0);
            for (const std::size_t ycc : {std::size_t{488 + 56}, std::size_t{488 + 176}}) {
                for (const std::size_t nil : {std::size_t{28}, std::size_t{48}, std::size_t{68}}) {
                    for (std::size_t k = 1; k < 4; ++k) padding[ycc + nil + k] = 1;
                }
            }
            int differing = 0;
            for (std::size_t i = 0; i < ParametersSize; ++i) {
                if (mask[i] != 0 && padding[i] == 0 && parameters.Bytes[i] != out[i]) {
                    if (differing < 12) MESSAGE(stem << " byte " << i << ": " << int(parameters.Bytes[i]) << " / " << int(out[i]));
                    ++differing;
                }
            }
            CHECK(differing == 0);
            ++compared;
        }
    }
    CHECK(compared == 4);
}

// The identity option raises the context flag 0x200 and nothing else of the context; forceColorResolution is not read
// by the flags builder.
TEST_CASE("GlassConfiguration: the identity option raises context flag 0x200") {
    GlassConfiguration configuration;
    configuration.Width = 100.0;
    configuration.Height = 40.0;
    ParametersContext plain{};
    GlassContext(configuration, plain);
    configuration.Options = GlassOptionIdentity | GlassOptionForceColorResolution;
    ParametersContext identity{};
    GlassContext(configuration, identity);
    std::uint64_t plainFlags, identityFlags;
    std::memcpy(&plainFlags, plain.Bytes + 264, 8);
    std::memcpy(&identityFlags, identity.Bytes + 264, 8);
    CHECK(identityFlags == (plainFlags | 0x200));
    std::memset(plain.Bytes + 256, 0, 16);
    std::memset(identity.Bytes + 256, 0, 16);
    CHECK(std::memcmp(plain.Bytes, identity.Bytes, sizeof plain.Bytes) == 0);
}

// Style flag 8 (resolveLayers, 0x195f471a4..0x195f4723c): the identity option without forceColorResolution gets it;
// the materialize's start glass, with both, does not.
TEST_CASE("GlassConfiguration: style flag 8 of the identity option, unless forceColorResolution") {
    GlassConfiguration configuration;
    CHECK(GlassIdentityStyleFlag(configuration) == 0);
    configuration.Options = GlassOptionIdentity;
    CHECK(GlassIdentityStyleFlag(configuration) == 8);
    configuration.Options = GlassOptionIdentity | GlassOptionForceColorResolution;
    CHECK(GlassIdentityStyleFlag(configuration) == 0);
}

// The identity glass resolved whole: the regular capsule's layers drawn from the identity Parameters (no blur, no
// refraction, a key highlight of opacity 0), with no seam.
TEST_CASE("ResolveGlass: the identity glass of the regular capsule") {
    for (const GlassAppearance appearance : {GlassAppearance::Light, GlassAppearance::Dark}) {
        GlassConfiguration configuration;
        configuration.Width = 100.0;
        configuration.Height = 40.0;
        configuration.Appearance = appearance;
        configuration.Options = GlassOptionIdentity | GlassOptionForceColorResolution;
        const ResolvedGlass glass = ResolveGlass(configuration);
        CHECK(glass.Seams.Reached.empty());
        for (const std::string& seam : glass.Seams.Reached) MESSAGE(seam);
        float keyOpacity = 1.0f;
        std::memcpy(&keyOpacity, glass.Parameters.Bytes + 488 + 24, 4);
        CHECK(keyOpacity == 0.0f);
        CHECK(glass.Parameters.Bytes[216 + 52] == 1);
        std::uint64_t flags;
        std::memcpy(&flags, glass.Recipe.Bytes + ResolvedRecipeFlags, 8);
        CHECK((flags & 0x200) != 0);
    }
}
