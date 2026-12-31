// GlassSpecToParameters (DesignLibrary sub_195EE9488, 26B131) against the bytes Apple's machine code
// wrote for ten Specs in ten contexts, and the customer Defaults settings (sub_195F39974) against the
// 102 bytes Apple's builder returned. The cases are under GlassierReferences/DesignLibrary/SpecToParameters
// (gitignored); without them each test prints NOT VERIFIED and fails.
#include "Material/Recipe/Defaults.h"
#include <Glassier/Material/SpecToParameters.h>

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
    return AppleResource("DesignLibrary/SpecToParameters/Defaults.bin").parent_path();
}

// The settings' bytes the builder defines with a value Glassier reproduces: not padding (15,
// 44..47, 57..63, 77..79, 86..87) and not the two words that hold the addresses of Swift's empty
// singletons in Apple's process (16..23, 32..39).
bool DefaultsSettingsByteIsCompared(std::size_t index) {
    if (index == 15 || (index >= 44 && index <= 47) || (index >= 57 && index <= 63) ||
        (index >= 77 && index <= 79) || (index >= 86 && index <= 87)) {
        return false;
    }
    return !((index >= 16 && index <= 23) || (index >= 32 && index <= 39));
}

} // namespace

TEST_CASE("GlassSpecToParameters writes Apple's bytes for the ten judged cases") {
    const std::filesystem::path dir = CasesDir();
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/SpecToParameters is absent\n";
        return;
    }
    int cases = 0;
    long compared = 0;
    for (const char* name : {"00", "04", "06", "12", "14", "16", "20", "28", "32", "36"}) {
        CAPTURE(name);
        const std::filesystem::path at = dir / name;
        const std::vector<std::uint8_t> specBytes = ReadAll(at / "spec.bin");
        const std::vector<std::uint8_t> contextBytes = ReadAll(at / "context.bin");
        const std::vector<std::uint8_t> expected = ReadAll(at / "expected.bin");
        const std::vector<std::uint8_t> mask = ReadAll(at / "mask.bin");
        REQUIRE(specBytes.size() == SpecSize);
        REQUIRE(contextBytes.size() >= sizeof(ParametersContext));
        REQUIRE(expected.size() == ParametersSize);
        REQUIRE(mask.size() == ParametersSize);

        Spec spec{};
        std::memcpy(spec.Bytes, specBytes.data(), SpecSize);
        // The estimators' buckets: a Swift array object (count at +16, the floats from +32) whose
        // address the Spec holds at 8.
        alignas(16) std::uint8_t buckets[64] = {};
        if (std::filesystem::exists(at / "buckets.bin")) {
            const std::vector<std::uint8_t> floats = ReadAll(at / "buckets.bin");
            REQUIRE(floats.size() % 4 == 0);
            REQUIRE(32 + floats.size() <= sizeof buckets);
            const std::uint64_t count = floats.size() / 4;
            std::memcpy(buckets + 16, &count, 8);
            std::memcpy(buckets + 32, floats.data(), floats.size());
            const std::uint64_t address = std::bit_cast<std::uintptr_t>(&buckets[0]);
            std::memcpy(spec.Bytes + 8, &address, 8);
        }

        ParametersContext context{};
        std::memcpy(context.Bytes, contextBytes.data(), sizeof context.Bytes);
        // The Environment's features: an object whose byte +16 the function reads.
        alignas(16) std::uint8_t features[64] = {};
        std::uint64_t featuresAddress = 0;
        if (std::filesystem::exists(at / "features.bin")) {
            const std::vector<std::uint8_t> value = ReadAll(at / "features.bin");
            REQUIRE(value.size() == 1);
            features[16] = value[0];
            featuresAddress = std::bit_cast<std::uintptr_t>(&features[0]);
        }
        std::memcpy(context.Bytes + 256, &featuresAddress, 8);

        Parameters result{};
        const bool complete = GlassSpecToParameters(spec, context, result);
        CHECK(complete);

        int mismatches = 0;
        for (std::size_t i = 0; i < ParametersSize; ++i) {
            if (mask[i] == 0) {
                continue;
            }
            ++compared;
            if (result.Bytes[i] != expected[i]) {
                if (++mismatches <= 16) {
                    std::cout << "case " << name << " byte " << i << ": got " << int(result.Bytes[i])
                              << ", Apple " << int(expected[i]) << "\n";
                }
            }
        }
        CHECK(mismatches == 0);
        ++cases;
    }
    std::cout << "GlassSpecToParameters: " << cases << " cases, " << compared << " bytes compared\n";
}

TEST_CASE("The customer Defaults settings are the 102 bytes Apple's builder returned") {
    const std::filesystem::path dir = CasesDir();
    if (dir.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/SpecToParameters/Defaults.bin is absent\n";
        return;
    }
    const std::vector<std::uint8_t> expected = ReadAll(dir / "Defaults.bin");
    REQUIRE(expected.size() == DefaultsSettingsSize);
    const DefaultsSettings settings = CustomerDefaultsSettings();
    std::uint8_t bytes[sizeof(DefaultsSettings)];
    std::memcpy(bytes, &settings, sizeof settings);
    for (std::size_t i = 0; i < DefaultsSettingsSize; ++i) {
        CAPTURE(i);
        if (!DefaultsSettingsByteIsCompared(i)) {
            continue;
        }
        CHECK(int(bytes[i]) == int(expected[i]));
    }
}
