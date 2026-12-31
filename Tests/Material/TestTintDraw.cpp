// The CPU side of the tint group's draws (Material/Tint/TintDraw): the arguments of texture function 61 and the encodings
// of its function arguments and of blend 42's, judged byte for byte against QuartzCore 26B131 run by `re judge --runtime 1`
// (Glassier-Evidence Tools/Glass/UberSpecCases.py writes GlassierReferences/QuartzCore/UberEncoding/function_args_tf61.txt and
// blend_args_42.txt; without them those cases print NOT VERIFIED and fail). The rest is checked against the readings each
// case cites.
#include <Glassier/Material/KeyFillHighlight.h>
#include "Material/Tint/TintDraw.h"

#include <doctest/doctest.h>

#include <bit>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier::Material;
using namespace Glassier::Material::Tint;

namespace {

std::filesystem::path EncodingFile(const char* name)
{
    return AppleResource(std::filesystem::path("QuartzCore/UberEncoding") / name);
}

std::vector<std::uint8_t> Hex(const std::string& text)
{
    std::vector<std::uint8_t> out;
    for (size_t i = 0; i + 1 < text.size(); i += 2) out.push_back(std::uint8_t(std::stoul(text.substr(i, 2), nullptr, 16)));
    return out;
}

} // namespace

TEST_CASE("SdfGradientArguments: SDFNode::apply effect 3's stores")
{
    const auto a = SdfGradientArguments(2.5f, std::vector<float>{-1.0f, 0.0f, 10.0f}, {0x3C00, 0x3800, 0x0000, 0xBC00});
    CHECK(a[0] == 2.5f);
    CHECK(a[1] == -1.0f);
    CHECK(a[2] == 10.0f);
    CHECK(std::bit_cast<std::uint32_t>(a[3]) == std::bit_cast<std::uint32_t>(-1.0f / 11.0f));
    CHECK(a[20] == 1.0f);
    CHECK(a[21] == 0.5f);
    CHECK(a[22] == 0.0f);
    CHECK(a[23] == -1.0f);
    const auto bare = SdfGradientArguments(0.0f, std::nullopt, {0, 0, 0, 0});
    CHECK(bare[1] == 0.0f);
    CHECK(bare[2] == 1.0f);
    CHECK(bare[3] == -1.0f);
}

TEST_CASE("encode_uniform_function_args for texture function 61 equals QuartzCore's on every judged encoding (26B131)")
{
    const auto file = EncodingFile("function_args_tf61.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/UberEncoding/function_args_tf61.txt (UberSpecCases.py writes it)\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0, unchanged = 0;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        int tf = 0, start = 0, end = 0, flag = 0;
        std::string argsHex, oldHex, writtenHex;
        words >> tf >> start >> argsHex >> oldHex >> writtenHex >> end >> flag;
        CHECK(tf == 61);
        std::array<float, 60> arguments{};
        const auto argBytes = Hex(argsHex);
        REQUIRE(argBytes.size() == 240);
        std::memcpy(arguments.data(), argBytes.data(), 240);
        alignas(16) std::uint8_t memory[96];
        const auto old = Hex(oldHex);
        std::memcpy(memory, old.data(), 96);
        std::uint8_t* destination = memory + start;
        bool changed = false;
        EncodeSdfGradientFunctionArgs(arguments, destination, changed);
        INFO(line.substr(0, 12));
        CHECK(std::vector<std::uint8_t>(memory, memory + 96) == Hex(writtenHex));
        CHECK(destination - memory == end);
        CHECK(changed == (flag != 0));
        if (flag == 0) ++unchanged;
        ++cases;
    }
    CHECK(cases == 10);
    CHECK(unchanged > 0);
}

// Blend 42 takes the 24 floats of the compositing record like blend 43 (blend_function_info[42] flags 8); the encoder is
// SdfEffect's, judged here on blend 42 itself.
TEST_CASE("encode_uniform_blend_arg of blend 42 equals QuartzCore's on every judged encoding (26B131)")
{
    const auto file = EncodingFile("blend_args_42.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/UberEncoding/blend_args_42.txt (UberSpecCases.py writes it)\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        int blend = 0, start = 0, end = 0, flag = 0;
        std::string recordHex, oldHex, writtenHex;
        words >> blend >> start >> recordHex >> oldHex >> writtenHex >> end >> flag;
        CHECK(blend == kBackdropAwareVibrantBlend);
        std::array<float, 24> record{};
        const auto recordBytes = Hex(recordHex);
        REQUIRE(recordBytes.size() == 96);
        std::memcpy(record.data(), recordBytes.data(), 96);
        alignas(16) std::uint8_t memory[96];
        const auto old = Hex(oldHex);
        std::memcpy(memory, old.data(), 96);
        std::uint8_t* destination = memory + start;
        bool changed = false;
        SdfEffect::EncodeUniformBlendArg(std::uint8_t(blend), record, destination, changed);
        INFO(line.substr(0, 12));
        CHECK(std::vector<std::uint8_t>(memory, memory + 96) == Hex(writtenHex));
        CHECK(destination - memory == end);
        CHECK(changed == (flag != 0));
        ++cases;
    }
    CHECK(cases == 8);
}

TEST_CASE("PrepareCompositingBackdropAwareVibrantColorMatrix: type 780's record under blend 42")
{
    SdfEffect::VibrantColorMatrixFilter filter;
    for (std::size_t i = 0; i < 20; ++i) filter.matrix[i] = float(i) * 0.1f;
    filter.clamp = 0.5f;
    filter.clampPreservesHue = true;
    filter.backdropAware = true;
    const auto plain = SdfEffect::PrepareCompositingVibrantColorMatrix(filter, 1.25f, 2.2f);
    const auto aware = PrepareCompositingBackdropAwareVibrantColorMatrix(filter, 1.25f, 2.2f);
    CHECK(aware.blend == 42);
    CHECK(aware.record == plain.record);
    CHECK(aware.layerBlendWordBits == plain.layerBlendWordBits);
    CHECK(aware.layerFlags == plain.layerFlags);
}

// ImagingNode::render (0x18dd89c58 ~320-445): the node's bounds grown by one pixel each way (kept when a side passes
// 1073741822, emptied when a grown side drops below 1, left as they are when the smaller side is below 1), the clip bounds
// met with the current surface's, then with the grown node.
TEST_CASE("ImplicitBackdropBounds: the node grown by one, within the clip and the current surface")
{
    using B = Filter::Bounds;
    const auto same = [](const B& a, const B& b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; };
    CHECK(same(ImplicitBackdropBounds({10, 20, 30, 40}, {0, 0, 100, 100}, {0, 0, 100, 100}), B {9, 19, 32, 42}));
    CHECK(same(ImplicitBackdropBounds({0, 0, 30, 40}, {0, 0, 100, 100}, {0, 0, 100, 100}), B {0, 0, 31, 41}));
    CHECK(same(ImplicitBackdropBounds({10, 20, 30, 40}, {15, 0, 100, 100}, {0, 0, 20, 100}), B {15, 19, 5, 42}));
    // An empty clip, or a clip outside the surface, is nothing.
    CHECK(ImplicitBackdropBounds({10, 20, 30, 40}, {0, 0, 0, 100}, {0, 0, 100, 100}).w == 0);
    CHECK(ImplicitBackdropBounds({10, 20, 30, 40}, {200, 0, 10, 10}, {0, 0, 100, 100}).w == 0);
    // A node with a side below 1 is not grown.
    CHECK(same(ImplicitBackdropBounds({10, 20, 0, 40}, {0, 0, 100, 100}, {0, 0, 100, 100}), B {0, 0, 0, 0}));
}

// ImagingNode::render (~306-318): blend 42 into a surface with no parent (the window's own target) and no detached layer
// becomes 43, the destination standing for the backdrop; with a parent it stays and the backdrop is captured.
TEST_CASE("ImplicitBackdropBlend: 42 into the root target is 43; under an offscreen it stays 42")
{
    CHECK(ImplicitBackdropBlend(42, false, false) == 43);
    CHECK(ImplicitBackdropBlend(42, false, true) == 42);
    CHECK(ImplicitBackdropBlend(42, true, false) == 42);
    CHECK(ImplicitBackdropBlend(3, false, false) == 3);
    CHECK(kImplicitBackdropSurfaceFlags == 0x80Fu);
}

// SDFNode::apply effect 2 (0x18dfc19f8 ~597-612): texture function 60, Context+176 the render layer's effect offset (+164),
// +180..+188 zero, +256 the effect's colour (+24) times the node's colour halves (its tail +80) when they are not 1.
TEST_CASE("SdfFillArguments: SDFNode::apply effect 2's stores")
{
    const std::array<std::uint16_t, 4> ones {0x3C00, 0x3C00, 0x3C00, 0x3C00};
    const auto a = SdfFillArguments(2.5f, {1.0f, 0.5f, 0.25f, 1.0f}, ones);
    CHECK(a[0] == 2.5f);
    CHECK(a[1] == 0.0f);
    CHECK(a[2] == 0.0f);
    CHECK(a[3] == 0.0f);
    CHECK(a[20] == 1.0f);
    CHECK(a[21] == 0.5f);
    CHECK(a[22] == 0.25f);
    CHECK(a[23] == 1.0f);
    const std::array<std::uint16_t, 4> half {0x3800, 0x3800, 0x3800, 0x3800};
    const auto b = SdfFillArguments(0.0f, {1.0f, 0.5f, 0.25f, 1.0f}, half);
    CHECK(b[20] == 0.5f);
    CHECK(b[21] == 0.25f);
    CHECK(b[23] == 0.5f);
    CHECK(kSdfFillTextureFunction == 60);
}

// texture_function_info[60] (0x18e105dc4, `00 8c 8c 00 00 00 00 00`): two half4s, from Context+176 and +256, the second
// at the next 8; flags 0.
TEST_CASE("encode_uniform_function_args for texture function 60: two half4s")
{
    std::array<float, 60> arguments {};
    arguments[0] = 1.5f;
    arguments[20] = 1.0f, arguments[21] = 0.5f, arguments[22] = 0.25f, arguments[23] = 0.75f;
    alignas(16) std::uint8_t out[32] {};
    std::uint8_t* at = out;
    bool changed = false;
    SdfEffect::EncodeUniformFunctionArgs(arguments, 60, at, changed);
    CHECK(changed);
    CHECK(at == out + 16);
    std::uint16_t h[8];
    std::memcpy(h, out, 16);
    CHECK(h[0] == 0x3E00);
    CHECK(h[1] == 0);
    CHECK(h[4] == 0x3C00);
    CHECK(h[5] == 0x3800);
    CHECK(h[6] == 0x3400);
    CHECK(h[7] == 0x3A00);
}
