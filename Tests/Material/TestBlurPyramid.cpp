// The blur pyramid's parameters (QuartzCore CA::OGL::compute_variable_blur_parameters, 26B131) against the records Apple's
// function wrote for 40 inputs, run by re judge (Glassier-Evidence Tools/Glass/VariableBlurParametersCases.py writes them to
// GlassierReferences/QuartzCore/VariableBlurParameters/cases.txt). Without the cases the test prints NOT VERIFIED and fails.
#include <Glassier/Material/BlurPyramid.h>

#include <doctest/doctest.h>

#include <bit>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier::Material;

namespace {

std::filesystem::path CasesFile() {
    return AppleResource("QuartzCore/VariableBlurParameters/cases.txt");
}

} // namespace

TEST_CASE("VariableBlurParameters writes the record Apple's compute_variable_blur_parameters writes") {
    const auto file = CasesFile();
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/VariableBlurParameters/cases.txt\n";
        return;
    }
    std::ifstream stream(file);
    std::string line;
    int cases = 0;
    while (std::getline(stream, line)) {
        if (line.empty()) continue;
        std::istringstream words(line);
        unsigned width, height, fill, outset;
        Bounds bounds;
        std::string low, high, scale, record;
        words >> width >> height >> bounds.x >> bounds.y >> bounds.w >> bounds.h >> low >> high >> scale >> fill >> outset >> record;
        const auto bits = [](const std::string& hex) { return std::bit_cast<float>(std::uint32_t(std::stoul(hex, nullptr, 16))); };
        const VariableBlurParameters got =
            ComputeVariableBlurParameters(width, height, bounds, bits(low), bits(high), bits(scale), fill != 0, outset != 0);
        std::uint8_t bytes[sizeof(VariableBlurParameters)];
        std::memcpy(bytes, &got, sizeof bytes);
        const auto expected = FromHex(record);
        REQUIRE(expected.size() == sizeof bytes);
        INFO(line);
        for (size_t i = 0; i < sizeof bytes; ++i) {
            if (i >= 0x24 && i < 0x28) continue;  // padding Apple's function does not write
            INFO("byte " << i);
            CHECK(bytes[i] == expected[i]);
        }
        ++cases;
    }
    CHECK(cases == 40);
}

TEST_CASE("AccumulateGlassBackgroundBlur: r times the least and the largest blur opacity, widened by the shadow, bleed and fill radii") {
    // Every default: r 30, opacities 1, 0.1, 0.1, 0.4; the shadow (vibrancy 1) widens by 12.5, the bleed (opacity 1) by 50.
    BackdropGroupBlur group;
    CHECK(group.minRadius == std::numeric_limits<float>::max());
    CHECK(group.maxRadius == 0.0f);
    CHECK_FALSE(group.hasBlurFill);
    const Glassier::Material::Filter::KeyValueArray none;
    AccumulateGlassBackgroundBlur(group, none);
    CHECK(group.minRadius == 30.0f * 0.1f);
    CHECK(group.maxRadius == 50.0f);
    CHECK_FALSE(group.hasBlurFill);

    // No shadow, no bleed, a fill: r 10, opacities 0.5, 0.2, 0.8, 0.3 give 2..8, the fill radius 1 widens the least.
    BackdropGroupBlur second;
    Glassier::Material::Filter::KeyValueArray keys;
    keys.set_numbers("inputBlurRadius", {10.0});
    keys.set_numbers("inputBlurOpacity0", {0.5});
    keys.set_numbers("inputBlurOpacity1", {0.2});
    keys.set_numbers("inputBlurOpacity2", {0.8});
    keys.set_numbers("inputBlurOpacity3", {0.3});
    keys.set_numbers("inputShadowOpacity", {0.0});
    keys.set_numbers("inputBleedOpacity", {0.0});
    keys.set_numbers("inputBlurFillNormalOpacity", {0.5});
    keys.set_numbers("inputBlurFillBlurRadius", {1.0});
    AccumulateGlassBackgroundBlur(second, keys);
    CHECK(second.minRadius == 1.0f);
    CHECK(second.maxRadius == 10.0f * static_cast<float>(0.8));
    CHECK(second.hasBlurFill);

    // A second filter: the range is the union, has_fill stays set.
    Glassier::Material::Filter::KeyValueArray other;
    other.set_numbers("inputBlurRadius", {20.0});
    other.set_numbers("inputShadowOpacity", {0.0});
    other.set_numbers("inputBleedOpacity", {0.0});
    AccumulateGlassBackgroundBlur(second, other);
    CHECK(second.minRadius == 1.0f);
    CHECK(second.maxRadius == 20.0f);
    CHECK(second.hasBlurFill);
}

TEST_CASE("PrepareBlurMipmap: the radii times the capture scale and the transform's largest scale, outset, the scale passed") {
    BackdropGroupBlur group;
    group.minRadius = 3.0f;
    group.maxRadius = 50.0f;
    Glassier::Material::Filter::Surface source;
    source.width = source.extent_w = 256;
    source.height = source.extent_h = 128;
    Glassier::Material::Filter::Transform identity;
    identity.m[0] = identity.m[5] = identity.m[10] = identity.m[15] = 1.0;

    const auto scaled = PrepareBlurMipmap(group, source, identity, 2.0f);
    REQUIRE(scaled.has_value());
    const VariableBlurParameters expected = ComputeVariableBlurParameters(256, 128, {0, 0, 256, 128}, 6.0f, 100.0f, 2.0f, false, true);
    CHECK(std::memcmp(&*scaled, &expected, 0x24) == 0);
    CHECK(std::memcmp(reinterpret_cast<const char*>(&*scaled) + 0x28, reinterpret_cast<const char*>(&expected) + 0x28, 0x20) == 0);

    // A matrix: the longer of the two columns (3 against 2).
    Glassier::Material::Filter::Transform matrix = identity;
    matrix.m[0] = 3.0;
    matrix.m[5] = 2.0;
    matrix.flags = Glassier::Material::Filter::Transform::kMatrix;
    group.hasBlurFill = true;
    const auto stretched = PrepareBlurMipmap(group, source, matrix, 1.0f);
    REQUIRE(stretched.has_value());
    const VariableBlurParameters wide = ComputeVariableBlurParameters(256, 128, {0, 0, 256, 128}, 9.0f, 150.0f, 1.0f, true, true);
    CHECK(stretched->minRadiusScaled == wide.minRadiusScaled);
    CHECK(stretched->maxRadiusScaled == wide.maxRadiusScaled);
    CHECK(stretched->levelCount == wide.levelCount);
    CHECK(stretched->bounds.x == wide.bounds.x);
    CHECK(stretched->bounds.w == wide.bounds.w);

    // No pyramid for an empty source or a group whose largest radius is 0.
    Glassier::Material::Filter::Surface empty;
    CHECK_FALSE(PrepareBlurMipmap(group, empty, identity, 1.0f).has_value());
    BackdropGroupBlur flat;
    flat.minRadius = 0.0f;
    CHECK_FALSE(PrepareBlurMipmap(flat, source, identity, 1.0f).has_value());

    // The source's scale after the pyramid: halved when it skipped its base level.
    CHECK(PrepareBlurMipmapSourceScale(2.0f, true) == 1.0f);
    CHECK(PrepareBlurMipmapSourceScale(2.0f, false) == 2.0f);
}
