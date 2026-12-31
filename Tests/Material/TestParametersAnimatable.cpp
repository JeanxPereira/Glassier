// The Parameters between two glasses (26B131): GlassCompositeParameters' weighted branch, Parameters.animatableData's
// getter, scale, +=, zero and setter, against the frames Apple's own functions made under `re judge --runtime 1`
// (Glassier-Evidence Tools/Glass/ParametersAnimatableCases.py, into GlassierReferences/DesignLibrary/ParametersAnimatable:
// <Case>/p000..p100.bin and .mask.bin, G.data.bin, G2.data.bin, default.bin). G is the regular capsule
// (RegularRecipe/<Case>/05-DisableUncessaryLayers.out.bin), G2 its identity glass (IdentityRecipe/<Case>-keep1.out.bin).
// Without the cases each test prints NOT VERIFIED and fails.
#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Material/GlassMix.h>
#include "Material/Recipe/IdentityRecipe.h"

#include <doctest/doctest.h>

#include <array>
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

Parameters ParametersOf(const std::vector<std::uint8_t>& bytes) {
    REQUIRE(bytes.size() >= ParametersSize);
    Parameters parameters{};
    std::memcpy(parameters.Bytes, bytes.data(), ParametersSize);
    return parameters;
}

struct Ends {
    Parameters G{};
    Parameters G2{};
    std::filesystem::path Frames;
};

bool LoadEnds(const char* name, Ends& ends) {
    const std::filesystem::path animatable = AppleDir("ParametersAnimatable");
    const std::filesystem::path regular = AppleDir("RegularRecipe");
    const std::filesystem::path identity = AppleDir("IdentityRecipe");
    if (animatable.empty() || regular.empty() || identity.empty() || !std::filesystem::exists(animatable / name / "p100.bin")) {
        return false;
    }
    ends.G = ParametersOf(ReadAll(regular / name / "05-DisableUncessaryLayers.out.bin"));
    ends.G2 = ParametersOf(ReadAll(identity / (std::string(name) + "-keep1.out.bin")));
    ends.Frames = animatable / name;
    return true;
}

constexpr std::array<int, 5> kProgress = {0, 25, 50, 75, 100};

std::string FrameStem(int percent) {
    std::string digits = std::to_string(percent);
    while (digits.size() < 3) digits.insert(digits.begin(), '0');
    return "p" + digits;
}

int CountDifferences(const std::uint8_t* ours, const std::vector<std::uint8_t>& apple, const std::vector<std::uint8_t>& mask,
                     const std::string& label) {
    int differing = 0;
    for (std::size_t i = 0; i < apple.size(); ++i) {
        if (mask[i] != 0 && ours[i] != apple[i]) {
            if (differing < 12) MESSAGE(label << " byte " << i << ": " << int(ours[i]) << " / " << int(apple[i]));
            ++differing;
        }
    }
    return differing;
}

} // namespace

TEST_CASE("DefaultParameters: the default Apple's once builds (default.bin)") {
    const std::filesystem::path animatable = AppleDir("ParametersAnimatable");
    if (animatable.empty() || !std::filesystem::exists(animatable / "default.bin")) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/ParametersAnimatable not found (ParametersAnimatableCases.py)\n";
        return;
    }
    const std::vector<std::uint8_t> apple = ReadAll(animatable / "default.bin");
    REQUIRE(apple.size() == ParametersSize);
    const std::vector<std::uint8_t> all(ParametersSize, 1);
    CHECK(CountDifferences(DefaultParameters().Bytes, apple, all, "default") == 0);
}

TEST_CASE("Parameters.animatableData getter: judged on the regular capsule and its identity glass") {
    for (const char* name : {"CapsuleLight", "CapsuleDark"}) {
        Ends ends;
        if (!LoadEnds(name, ends)) {
            Unverified() << "NOT VERIFIED: ParametersAnimatable/" << name << " not found (ParametersAnimatableCases.py)\n";
            continue;
        }
        for (const char* end : {"G", "G2"}) {
            const std::vector<std::uint8_t> apple = ReadAll(ends.Frames / (std::string(end) + ".data.bin"));
            const std::vector<std::uint8_t> mask = ReadAll(ends.Frames / (std::string(end) + ".data.mask.bin"));
            REQUIRE(apple.size() == AnimatableDataSize);
            REQUIRE(mask.size() == AnimatableDataSize);
            ParametersAnimatable data{};
            ParametersAnimatableData(std::string(end) == "G" ? ends.G : ends.G2, data);
            CHECK(CountDifferences(data.Bytes, apple, mask, std::string(name) + " " + end) == 0);
        }
    }
}

// The frames of the weighted branch: zero += scale(A(G2), 1 - p) += scale(A(G), p), set into the default Parameters.
TEST_CASE("GlassCompositeWeightedParameters: the judged frames at p = 0, 0.25, 0.5, 0.75, 1, light and dark") {
    int compared = 0;
    for (const char* name : {"CapsuleLight", "CapsuleDark"}) {
        Ends ends;
        if (!LoadEnds(name, ends)) {
            Unverified() << "NOT VERIFIED: ParametersAnimatable/" << name << " not found (ParametersAnimatableCases.py)\n";
            continue;
        }
        for (const int percent : kProgress) {
            const double p = percent / 100.0;
            const std::vector<std::uint8_t> apple = ReadAll(ends.Frames / (FrameStem(percent) + ".bin"));
            const std::vector<std::uint8_t> mask = ReadAll(ends.Frames / (FrameStem(percent) + ".mask.bin"));
            REQUIRE(apple.size() == ParametersSize);
            REQUIRE(mask.size() == ParametersSize);
            const Parameters keys[2] = {ends.G2, ends.G};
            const double weights[2] = {1.0 - p, p};
            Parameters frame{};
            Seams seams;
            GlassCompositeWeightedParameters(keys, weights, frame, seams);
            CHECK(seams.Reached.empty());
            CHECK(CountDifferences(frame.Bytes, apple, mask, std::string(name) + " " + FrameStem(percent)) == 0);
            ++compared;
        }
    }
    if (compared != 0) CHECK(compared == 10);
}

// The materialize's glass resolved whole by Glassier (its own regular recipe, identity modifier and weighted branch) at
// the judged progresses: Apple's frames after the composite's refraction normalization, for the 120 x 44 capsule the
// cases ran on.
TEST_CASE("ResolveGlassMixed: the regular capsule's materialize at the judged frames") {
    for (const char* name : {"CapsuleLight", "CapsuleDark"}) {
        Ends ends;
        if (!LoadEnds(name, ends)) {
            Unverified() << "NOT VERIFIED: ParametersAnimatable/" << name << " not found (ParametersAnimatableCases.py)\n";
            continue;
        }
        GlassConfiguration configuration;
        configuration.Appearance = std::string(name) == "CapsuleDark" ? GlassAppearance::Dark : GlassAppearance::Light;
        configuration.Width = 120.0;
        configuration.Height = 44.0;
        for (const int percent : kProgress) {
            const std::vector<std::uint8_t> apple = ReadAll(ends.Frames / (FrameStem(percent) + ".bin"));
            const std::vector<std::uint8_t> mask = ReadAll(ends.Frames / (FrameStem(percent) + ".mask.bin"));
            Parameters expected = ParametersOf(apple);
            NormalizeGlassCompositeRefraction(expected);
            const std::vector<std::uint8_t> normalized(expected.Bytes, expected.Bytes + ParametersSize);
            const ResolvedGlass glass = ResolveGlassMixed(configuration, percent / 100.0);
            CHECK(glass.Seams.Reached.empty());
            for (const std::string& seam : glass.Seams.Reached) MESSAGE(seam);
            CHECK(CountDifferences(glass.Parameters.Bytes, normalized, mask, std::string(name) + " " + FrameStem(percent)) == 0);
            CHECK(!glass.Layers.empty());
        }
    }
}

// At progress 1 the materialize's glass draws the glass's layers; at 0 the identity glass's.
TEST_CASE("ResolveGlassMixed: the layer stack is the regular glass's at every progress") {
    GlassConfiguration configuration;
    configuration.Width = 120.0;
    configuration.Height = 44.0;
    const ResolvedGlass glass = ResolveGlass(configuration);
    for (const double p : {0.0, 0.5, 1.0}) {
        const ResolvedGlass mixed = ResolveGlassMixed(configuration, p);
        REQUIRE(mixed.Layers.size() == glass.Layers.size());
        for (std::size_t i = 0; i < glass.Layers.size(); ++i) CHECK(mixed.Layers[i].Kind == glass.Layers[i].Kind);
    }
}

TEST_CASE("ResolveGlassMix: an app's mix ends at the glass itself, and starts from one that neither blurs nor bends") {
    GlassConfiguration configuration;
    configuration.Variant = GlassVariant::ControlCenter, configuration.Appearance = GlassAppearance::Dark;
    configuration.Width = 292.0, configuration.Height = 64.0;
    const auto input = [](const ResolvedGlass& glass, const std::string& key) {
        for (const FilterInput& one : glass.GlassBackground)
            if (one.Key == key) return one.Value[0];
        return 0.0;
    };
    const ResolvedGlass glass = ResolveGlass(configuration), whole = ResolveGlassMix(configuration, 1.0), none = ResolveGlassMix(configuration, 0.0);
    CHECK(std::equal(std::begin(whole.Parameters.Bytes), std::end(whole.Parameters.Bytes), std::begin(glass.Parameters.Bytes)));
    const double full = input(glass, "inputInnerRefractionAmount");
    REQUIRE(full != 0.0);
    CHECK(input(none, "inputInnerRefractionAmount") == 0.0);
    CHECK(input(ResolveGlassMix(configuration, 0.5), "inputInnerRefractionAmount") == doctest::Approx(full * 0.5));
}

// The states of Siri's island go from any to any other.
TEST_CASE("ResolveGlassSubvariants: every pair of the island's ends at the glass of its own, and has a highlight on the way") {
    constexpr std::uint16_t kinds[] = {9, 10, 11, 12, 13};
    GlassConfiguration configuration;
    configuration.Variant = GlassVariant::Siri, configuration.Appearance = GlassAppearance::Dark;
    configuration.Width = 420.0, configuration.Height = 200.0, configuration.Metrics = GlassSizeSmall;
    const auto same = [](const ResolvedGlass& a, const ResolvedGlass& b) {
        return std::equal(std::begin(a.Parameters.Bytes), std::end(a.Parameters.Bytes), std::begin(b.Parameters.Bytes));
    };
    for (const std::uint16_t from : kinds)
        for (const std::uint16_t to : kinds) {
            if (from == to) continue;
            CAPTURE(from);
            CAPTURE(to);
            const auto at = [&](double p) {
                const GlassSubvariantWeight weights[] = {{from, 1.0 - p}, {to, p}};
                return ResolveGlassSubvariants(configuration, weights);
            };
            const auto alone = [&](std::uint16_t kind) {
                const GlassSubvariantWeight weight[] = {{kind, 1.0}};
                return ResolveGlassSubvariants(configuration, weight);
            };
            CHECK(same(at(1.0), alone(to)));
            CHECK(same(at(0.0), alone(from)));
            const ResolvedGlass half = at(0.5);
            CHECK(same(half, alone(to)) == same(alone(from), alone(to)));   // some two have one recipe here
            CHECK_FALSE(half.Layers.empty());
            for (const double p : {0.01, 0.5, 0.99}) CHECK_NOTHROW(static_cast<void>(Glassier::Components::GlassHighlightLayerOf(at(p))));
        }
}
