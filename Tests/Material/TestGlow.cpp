// The glow of an interactive glass (SwiftUICore 26B131, FlexCoreInteractionModifier.FlexValue.updateGlow and GlowContainer; Glassier-
// Evidence Notes/SwiftUICore/FlexGlow26B131.md). The targets and springs are checked against the reading's own arithmetic; the
// two color matrices against Apple's functions judged by Glassier-Evidence\Tools\Glass\GlowCases.py
// (GlassierReferences\SwiftUICore\FlexGlow\Matrix). The blend they draw with, 42, is TestKernelParity's.
#include <doctest/doctest.h>

#include <Glassier/Material/Glow.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Material::Glow;

namespace {

std::filesystem::path AppleDir(const char* first, const char* second, const char* third) {
    return AppleResource(std::filesystem::path(first) / second / third);
}

GlowInput Pressed() {
    GlowInput input;
    input.gestureActive = true;
    input.size = {100.0, 40.0};
    input.start = {30.0, 20.0};
    input.location = {30.0, 20.0};
    input.bigGlowOpacity = 0.75;
    input.littleGlowOpacity = 0.5;
    input.littleGlowDissipationDistance = 50.0;
    return input;
}

} // namespace

TEST_CASE("glow targets: released, the glow goes out and the little one grows") {
    GlowInput input = Pressed();
    input.gestureActive = false;
    const GlowTargets t = GlowTargetsOf(input);
    CHECK(t.bigOpacity == 0.0);
    CHECK(t.littleOpacity == 0.0);
    CHECK(t.scale == 4.0);
    CHECK(t.bigResponse == 0.5);
    CHECK(t.littleResponse == 0.5);
    CHECK(t.radius == 60.0); // min(100, 40) * 1.5
}

TEST_CASE("glow targets: pressed within the dissipation distance") {
    const GlowTargets t = GlowTargetsOf(Pressed());
    CHECK(t.bigOpacity == 0.75);
    CHECK(t.littleOpacity == 0.5);
    CHECK(t.scale == 1.0);
    CHECK(t.bigResponse == 0.1);
    CHECK(t.littleResponse == 0.1);
}

TEST_CASE("glow targets: dragged beyond the dissipation distance the little glow halves and grows") {
    GlowInput input = Pressed();
    input.location = {30.0 + 30.0, 20.0 + 41.0}; // 50.8 away
    const GlowTargets t = GlowTargetsOf(input);
    CHECK(t.bigOpacity == 0.75);
    CHECK(t.littleOpacity == 0.25);
    CHECK(t.scale == 2.0);
    CHECK(t.littleResponse == 0.5);
    CHECK(t.bigResponse == 0.1);
    // At exactly the distance the glow is still the near one (the test is distance > threshold).
    input.location = {30.0 + 30.0, 20.0 + 40.0};
    CHECK(GlowTargetsOf(input).scale == 1.0);
}

TEST_CASE("glow targets: a gesture without the glow behavior, and the radius cap") {
    GlowInput input = Pressed();
    input.glowBehavior = false;
    GlowTargets t = GlowTargetsOf(input);
    CHECK(t.bigOpacity == 0.0);
    CHECK(t.littleOpacity == 0.0);
    CHECK(t.scale == 4.0);
    CHECK(t.bigResponse == 0.1);
    CHECK(t.littleResponse == 0.5);
    input.size = {400.0, 300.0};
    CHECK(GlowTargetsOf(input).radius == 160.0);
}

TEST_CASE("glow state: at rest it is the idle glow, a press starts the little glow at the pointer") {
    GlowState state;
    GlowValues v = state.Values();
    CHECK(v.bigOpacity == 0.0);
    CHECK(v.littleOpacity == 0.0);
    CHECK(v.scale == 4.0);
    CHECK(v.unstable == false);

    GlowInput input = Pressed();
    state.Update(input);
    v = state.Values();
    // The press put the scale on 1 and the position on the pointer at once (resetSpringState).
    CHECK(v.scale == 1.0);
    CHECK(v.x == 30.0);
    CHECK(v.y == 20.0);
    CHECK(v.radius == 60.0);
    state.Advance(1.0 / 60.0);
    state.Update(input);
    v = state.Values();
    CHECK(v.bigOpacity > 0.0);
    CHECK(v.bigOpacity < 0.75);
    CHECK(v.unstable == true);
    for (int i = 0; i < 600; ++i) {
        state.Advance(1.0 / 60.0);
        state.Update(input);
    }
    v = state.Values();
    CHECK(v.bigOpacity == doctest::Approx(0.75).epsilon(1e-6));
    CHECK(v.littleOpacity == doctest::Approx(0.5).epsilon(1e-6));
    CHECK(v.unstable == false);
}

TEST_CASE("glow state: the little glow follows the pointer and the release fades both out") {
    GlowState state;
    GlowInput input = Pressed();
    state.Update(input);
    for (int i = 0; i < 120; ++i) {
        state.Advance(1.0 / 60.0);
        state.Update(input);
    }
    input.location = {80.0, 10.0};
    for (int i = 0; i < 6; ++i) {
        state.Advance(1.0 / 60.0);
        state.Update(input);
    }
    GlowValues v = state.Values();
    CHECK(v.x > 30.0);
    CHECK(v.x < 80.0);
    for (int i = 0; i < 120; ++i) {
        state.Advance(1.0 / 60.0);
        state.Update(input);
    }
    CHECK(state.Values().x == doctest::Approx(80.0).epsilon(1e-4));
    input.gestureActive = false;
    for (int i = 0; i < 240; ++i) {
        state.Advance(1.0 / 60.0);
        state.Update(input);
    }
    v = state.Values();
    CHECK(std::abs(v.bigOpacity) < 1e-3);
    CHECK(std::abs(v.littleOpacity) < 1e-3);
    CHECK(v.scale == doctest::Approx(4.0).epsilon(1e-2));
}

TEST_CASE("glow state: reduce highlighting effects gives the idle glow") {
    GlowState state;
    GlowInput input = Pressed();
    input.reduceHighlightingEffects = true;
    state.Update(input);
    for (int i = 0; i < 60; ++i) {
        state.Advance(1.0 / 60.0);
        state.Update(input);
    }
    const GlowValues v = state.Values();
    CHECK(v.bigOpacity == 0.0);
    CHECK(v.littleOpacity == 0.0);
    CHECK(v.radius == 0.0);
    CHECK(v.x == 0.0);
    CHECK(v.scale == 1.0);
    CHECK(v.unstable == false);
}

TEST_CASE("glow matrices: judged on 26B131") {
    const std::filesystem::path root = AppleDir("SwiftUICore", "FlexGlow", "Matrix");
    if (root.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/SwiftUICore/FlexGlow/Matrix not found: run GlowCases.py\n";
        return;
    }
    const auto big = ReadAll(root / "Big" / "expected.bin");
    REQUIRE(big.size() == 80);
    CHECK(std::memcmp(GlowBigMatrix().M, big.data(), 80) == 0);
    for (const char* name : {"LittleLight", "LittleDark"}) {
        const bool dark = std::string(name) == "LittleDark";
        const auto expected = ReadAll(root / name / "expected.bin");
        const auto gray = ReadAll(root / name / "gray.bin");
        REQUIRE(expected.size() == 80);
        REQUIRE(gray.size() == 4);
        float g;
        std::memcpy(&g, gray.data(), 4);
        // The gray is powf of 0.43127963 or 0.7630332 to 2.4; numpy's powf may sit an ulp from libm's.
        CHECK(std::abs(GlowLittleGray(dark) - g) <= 1.2e-7f * std::abs(g));
        const auto m = GlowLittleMatrix(dark);
        if (GlowLittleGray(dark) == g) {
            for (int i = 0; i < 20; ++i) {
                float e;
                std::memcpy(&e, expected.data() + 4 * i, 4);
                CHECK_MESSAGE(std::memcmp(&m.M[i], &e, 4) == 0, std::string(name) << " element " << i << ": " << m.M[i] << " against " << e);
            }
        } else {
            for (int i = 0; i < 20; ++i) {
                float e;
                std::memcpy(&e, expected.data() + 4 * i, 4);
                CHECK_MESSAGE(std::abs(m.M[i] - e) <= 2e-6f * std::max(1.0f, std::abs(e)), std::string(name) << " " << i);
            }
        }
    }
}

TEST_CASE("glow layers: the little layer's diameter, shadow and place come from updateGlow's values") {
    GlowValues v;
    v.bigOpacity = 0.75;
    v.littleOpacity = 0.5;
    v.radius = 60.0;
    v.x = 30.0;
    v.y = 20.0;
    v.scale = 2.0;
    const GlowLayers layers = GlowLayersOf(v, false);
    CHECK(layers.big.opacity == 0.75);
    CHECK(layers.little.opacity == 0.5);
    CHECK(layers.little.diameter == 60.0);
    CHECK(layers.little.shadowRadius == 30.0);
    CHECK(layers.little.scale == 2.0);
    CHECK(layers.little.center.x == 30.0);
    CHECK(layers.little.center.y == 20.0);
    CHECK(layers.big.record == GlowRecordOf(GlowBigMatrix()));
    CHECK(layers.little.record == GlowRecordOf(GlowLittleMatrix(false)));
    CHECK(GlowLayersOf(v, true).little.record == GlowRecordOf(GlowLittleMatrix(true)));
}
