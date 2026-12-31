// The CPU side of the key/fill highlight's uber draw (Material/SdfEffect). get_config and encode_uniform_function_args are
// judged byte for byte against QuartzCore 26B131 run by `re judge --runtime 1` (Glassier-Evidence Tools/Glass/
// UberSpecCases.py writes GlassierReferences/QuartzCore/UberEncoding/); without those files those two cases print NOT
// VERIFIED and pass. The rest is checked by hand against the readings each case cites.
#include <Glassier/Material/KeyFillHighlight.h>
#include "Material/SdfEffect/UberSpec.h"

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier::Material::SdfEffect;

namespace {

std::filesystem::path CaseFile(const char* name)
{
    return AppleResource(std::filesystem::path("QuartzCore/UberEncoding") / name);
}

std::vector<std::uint8_t> Hex(const std::string& text)
{
    std::vector<std::uint8_t> out;
    for (size_t i = 0; i + 1 < text.size(); i += 2) out.push_back(std::uint8_t(std::stoul(text.substr(i, 2), nullptr, 16)));
    return out;
}

std::array<std::uint16_t, 4> Identity(std::array<std::uint16_t, 4> halves, float) { return halves; }

// The binary16 bits of a normal value these cases hold exactly.
std::uint16_t Half(float v)
{
    int e = 0;
    const float m = std::frexp(std::fabs(v), &e);  // v = m 2^e, m in [0.5, 1)
    return std::uint16_t((v < 0 ? 0x8000 : 0) | (e + 14) << 10 | (int(m * 2048.0f) & 0x3FF));
}

}  // namespace

TEST_CASE("get_config equals QuartzCore's on every judged spec (26B131)")
{
    const auto file = CaseFile("config.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/UberEncoding/config.txt (UberSpecCases.py writes it)\n";
        return;
    }
    std::ifstream in(file);
    std::string specHex, configHex;
    int cases = 0;
    while (in >> specHex >> configHex) {
        UberSpec spec;
        const auto bytes = Hex(specHex);
        std::copy(bytes.begin(), bytes.end(), spec.bytes.begin());
        const auto expected = Hex(configHex);
        const FragmentShaderConfig got = GetConfig(spec);
        INFO(specHex);
        CHECK(std::vector<std::uint8_t>(got.begin(), got.end()) == expected);
        ++cases;
    }
    CHECK(cases == 16);
}

// Each line of an UberSpecCases.py encoding file through EncodeUniformFunctionArgs; returns the number of lines, or -1
// (with NOT VERIFIED printed) when the file is missing.
static int CheckJudgedEncodings(const char* name)
{
    const auto file = CaseFile(name);
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/UberEncoding/" << name << " (UberSpecCases.py writes it)\n";
        return -1;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        int tf = 0, start = 0, end = 0, flag = 0;
        std::string argsHex, oldHex, writtenHex;
        words >> tf >> start >> argsHex >> oldHex >> writtenHex >> end >> flag;
        std::array<float, 60> arguments{};
        const auto argBytes = Hex(argsHex);
        std::memcpy(arguments.data(), argBytes.data(), 240);
        alignas(16) std::uint8_t memory[96];
        const auto old = Hex(oldHex);
        std::memcpy(memory, old.data(), 96);
        std::uint8_t* destination = memory + start;
        bool changed = false;
        EncodeUniformFunctionArgs(arguments, std::uint8_t(tf), destination, changed);
        INFO(line.substr(0, 12));
        CHECK(std::vector<std::uint8_t>(memory, memory + 96) == Hex(writtenHex));
        CHECK(destination - memory == end);
        CHECK(changed == (flag != 0));
        ++cases;
    }
    return cases;
}

TEST_CASE("encode_uniform_function_args equals QuartzCore's on every judged encoding (26B131)")
{
    const int cases = CheckJudgedEncodings("function_args.txt");
    if (cases >= 0) CHECK(cases == 8);
}

// Texture function 53, the vibrant colour matrix: texture_function_info[53] (0x18e105d8c) `00 ac 89 89`, twenty halves from
// Context+176 (the matrix render_vibrant_color_matrix stores), one from +256 (the clamp), one from +336 (preserve_hue).
TEST_CASE("encode_uniform_function_args for texture function 53 equals QuartzCore's on every judged encoding (26B131)")
{
    const int cases = CheckJudgedEncodings("function_args_tf53.txt");
    if (cases >= 0) CHECK(cases == 8);
}

// encode_uniform_blend_arg (0x18df603bc): blend_function_info[blend] (0x18e106024, three bytes each) flags 8 (blends 42
// and 43) narrow the 24 floats the draw state's +280 points at (the compositing vibrant colour matrix's record, Layer+88
// through the gstate's +56) to halves at the destination aligned up to 8, a half written only when it differs; flags
// without bits 1..3 write nothing; either way the destination ends 48 bytes past the aligned start. Flags 2 and 4 take
// other sources (the draw state's +288) and throw.
TEST_CASE("encode_uniform_blend_arg for the compositing vibrant colour matrix")
{
    std::array<float, 24> record{};
    for (std::size_t i = 0; i < 24; ++i) record[i] = float(i) * 0.25f - 1.0f;
    alignas(16) std::uint8_t memory[64]{};
    std::uint8_t* destination = memory + 2;
    bool changed = false;
    EncodeUniformBlendArg(43, record, destination, changed);
    CHECK(destination == memory + 56);
    CHECK(changed);
    for (std::size_t i = 0; i < 24; ++i) {
        std::uint16_t h = 0;
        std::memcpy(&h, memory + 8 + 2 * i, 2);
        if (record[i] == 0.0f) CHECK((h & 0x7FFF) == 0);
        else CHECK(h == Half(record[i]));
    }
    changed = false;
    destination = memory + 8;
    EncodeUniformBlendArg(43, record, destination, changed);
    CHECK_FALSE(changed);
    alignas(16) std::uint8_t untouched[64]{};
    destination = untouched + 1;
    EncodeUniformBlendArg(3, record, destination, changed);
    CHECK(destination == untouched + 56);
    CHECK(std::vector<std::uint8_t>(untouched, untouched + 64) == std::vector<std::uint8_t>(64, 0));
}

TEST_CASE("encode_uniform_blend_arg equals QuartzCore's on every judged encoding (26B131)")
{
    const auto file = CaseFile("blend_args.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/UberEncoding/blend_args.txt (UberSpecCases.py writes it)\n";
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
        std::array<float, 24> record{};
        const auto recordBytes = Hex(recordHex);
        REQUIRE(recordBytes.size() == 96);
        std::memcpy(record.data(), recordBytes.data(), 96);
        alignas(16) std::uint8_t memory[96];
        const auto old = Hex(oldHex);
        std::memcpy(memory, old.data(), 96);
        std::uint8_t* destination = memory + start;
        bool changed = false;
        EncodeUniformBlendArg(std::uint8_t(blend), record, destination, changed);
        INFO(line.substr(0, 12));
        CHECK(std::vector<std::uint8_t>(memory, memory + 96) == Hex(writtenHex));
        CHECK(destination - memory == end);
        CHECK(changed == (flag != 0));
        ++cases;
    }
    CHECK(cases == 8);
}

// Blends 58 and 59 (an SDF element's sdf_union and sdf_subtraction) take the draw state's +288 dword, LayerNode::apply's
// smoothness, as their first half (UberSpecCases.py, blend_args_sdf.txt: the state's eight floats after the record).
TEST_CASE("encode_uniform_blend_arg of blends 58 and 59 equals QuartzCore's on every judged encoding (26B131)")
{
    const auto file = CaseFile("blend_args_sdf.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/UberEncoding/blend_args_sdf.txt (UberSpecCases.py writes it)\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        int blend = 0, start = 0, end = 0, flag = 0;
        std::string recordHex, stateHex, oldHex, writtenHex;
        words >> blend >> start >> recordHex >> stateHex >> oldHex >> writtenHex >> end >> flag;
        std::array<float, 24> record{};
        std::array<float, 8> state{};
        const auto recordBytes = Hex(recordHex);
        const auto stateBytes = Hex(stateHex);
        REQUIRE(recordBytes.size() == 96);
        REQUIRE(stateBytes.size() == 32);
        std::memcpy(record.data(), recordBytes.data(), 96);
        std::memcpy(state.data(), stateBytes.data(), 32);
        alignas(16) std::uint8_t memory[96];
        const auto old = Hex(oldHex);
        std::memcpy(memory, old.data(), 96);
        std::uint8_t* destination = memory + start;
        bool changed = false;
        EncodeUniformBlendArg(std::uint8_t(blend), record, destination, changed, state);
        INFO(line.substr(0, 12));
        CHECK(std::vector<std::uint8_t>(memory, memory + 96) == Hex(writtenHex));
        CHECK(destination - memory == end);
        CHECK(changed == (flag != 0));
        ++cases;
    }
    CHECK(cases == 8);
}

// The constants KernelCases.py gives Apple's fixed_frag_lph_cph for the judged highlight cases (TestKernelParity): the
// function get_config + create_function_constants port computes them from the spec.
TEST_CASE("create_function_constants of the sampled SDF effect spec are the judged kernel cases' constants")
{
    for (std::uint8_t tf : {std::uint8_t(67), std::uint8_t(68)}) {
        const auto fc = CreateFunctionConstants(SampledSdfEffectSpec(tf));
        CHECK(fc.size() == 60);
        std::map<std::uint32_t, std::uint32_t> expected;
        for (const auto& [id, value] : fc) expected[id] = 0;
        expected[28] = tf;    // fc_texture_function
        expected[29] = 63;    // fc_blend_function
        expected[32] = 1;     // fc_image_count
        expected[7] = 1;      // fc_has_lod_bias
        expected[51] = 1;     // fc_plane_count0
        expected[53] = 1;     // fc_texcoord_count0
        expected[15] = 1;     // fc_has_image_0A
        CHECK(fc == expected);
    }
    CHECK_THROWS(CreateFunctionConstants(SampledSdfEffectSpec(1)));
}

// The constants KernelCases.py gives Apple's fixed_frag_lph_cph for the judged analytic-field cases (tf68_if20..22): the
// sampled spec's constants with image 0's function 20, 21 or 22, no image plane (image_plane_count[20..22] = 0) and so no
// image bound, no lod bias (20..22 are inside the mask 0x42000FFFE00), one texcoord.
TEST_CASE("create_function_constants of the analytic SDF effect spec are the judged kernel cases' constants")
{
    for (std::uint8_t f : {std::uint8_t(20), std::uint8_t(21), std::uint8_t(22)}) {
        const UberSpec spec = AnalyticSdfEffectSpec(68, f);
        CHECK(spec.ImageWord(0) == (0xE000 | f));
        const auto fc = CreateFunctionConstants(spec);
        std::map<std::uint32_t, std::uint32_t> expected;
        for (const auto& [id, value] : fc) expected[id] = 0;
        expected[28] = 68;    // fc_texture_function
        expected[29] = 63;    // fc_blend_function
        expected[32] = 1;     // fc_image_count
        expected[47] = f;     // fc_image_function0
        expected[53] = 1;     // fc_texcoord_count0
        CHECK(fc == expected);
    }
    CHECK_THROWS(AnalyticSdfEffectSpec(68, 19));
}

// configureLayer (0x18e075b64): the record's offsets; defaultValues (block 0x18e0757a4): the defaults.
TEST_CASE("configureLayer writes the defaults where SDFNode::apply reads them")
{
    KeyFillHighlightValues v;
    v.keyColor = RenderColor{{1.0f, 1.0f, 1.0f, 0.5f}, 2.0f};
    const KeyFillHighlightRecord r = ConfigureLayer(v);
    CHECK(r.bytes[152] == 8);
    CHECK(r.Float(36) == 0.5f);
    CHECK(r.Float(40) == 2.0f);
    CHECK(r.Float(72) == 0.5f);  // no fill colour: the key's
    CHECK(r.Float(76) == 2.0f);
    CHECK(r.Float(44) == 1.0f);
    CHECK(r.Float(48) == 0.0f);
    CHECK(r.Float(96) == 20.0f);
    CHECK(r.Float(100) == float(1.5707963267948966));
    CHECK(r.Float(104) == float(3.141592653589793));
    CHECK(r.Float(108) == 0.5f);
    CHECK(r.Float(116) == float(-1.5707963267948966));
    CHECK(r.Float(128) == 0.0f);
    CHECK(r.Float(140) == 1.0f);
    CHECK(r.bytes[144] == 0);
}

// SDFNode::apply effect 8 (0x18dfc19f8) with the defaults: no diffuse lobe, so one draw of 67; key limit fma(1, 20, 0),
// cos(pi), 1/0.5 - 2, the key's direction (sin, -cos) of pi/2, the fill's of -pi/2, curvature then the offset, the flag.
TEST_CASE("the default highlight is one draw of texture function 67")
{
    KeyFillHighlightValues v;
    v.keyColor = RenderColor{{0.25f, 0.5f, 0.75f, 1.0f}, 1.0f};
    KeyFillHighlightContext context;
    context.effectOffset = -3.0f;
    context.colorMatch = Identity;
    const auto draws = KeyFillHighlightDraws(ConfigureLayer(v), context);
    REQUIRE(draws.size() == 1);
    const EffectDraw& d = draws[0];
    CHECK(d.textureFunction == 67);
    CHECK(d.arguments[0] == 20.0f);
    CHECK(d.arguments[1] == std::cos(float(3.141592653589793)));
    CHECK(d.arguments[2] == 0.0f);
    CHECK(d.arguments[3] == std::sin(float(1.5707963267948966)));
    CHECK(d.arguments[4] == -std::cos(float(1.5707963267948966)));
    CHECK(d.arguments[8] == std::sin(float(-1.5707963267948966)));
    CHECK(d.arguments[10] == 1.0f);
    CHECK(d.arguments[11] == -3.0f);
    CHECK(d.arguments[12] == 1.0f);
    CHECK(d.arguments[20] == 0.25f);
    CHECK(d.arguments[42] == 0.75f);
    // through the encoder: sixteen halves, then the two colours
    alignas(8) std::uint8_t u[64] = {};
    std::uint8_t* p = u;
    bool changed = false;
    EncodeUniformFunctionArgs(d.arguments, d.textureFunction, p, changed);
    CHECK(p - u == 48);
    std::uint16_t h[24];
    std::memcpy(h, u, 48);
    CHECK(h[0] == Half(20.0f));
    CHECK(h[11] == Half(-3.0f));
    CHECK(h[16] == Half(0.25f));
    CHECK(h[22] == Half(0.75f));
}

// The lobes point opposite ways (key pi/2, fill -pi/2: dir1 = -dir0) and a diffuse lobe exists: one draw of 68, its
// diffuse limits the diffuse height scale times the lobes' limits.
TEST_CASE("opposite lobes with diffuse light are one draw of texture function 68; others are two draws of 67")
{
    KeyFillHighlightValues v;
    v.diffuseHeightScale = 0.5;
    v.diffuseAmountScale = 2.0;
    v.diffuseSpreadScale = 0.25;
    KeyFillHighlightContext context;
    context.colorMatch = Identity;
    auto draws = KeyFillHighlightDraws(ConfigureLayer(v), context);
    REQUIRE(draws.size() == 1);
    CHECK(draws[0].textureFunction == 68);
    CHECK(draws[0].arguments[12] == 10.0f);
    CHECK(draws[0].arguments[13] == std::cos(0.25f * float(3.141592653589793)));
    CHECK(draws[0].arguments[14] == float(1.0 / double(2.0f * 0.5f) - 2.0));
    CHECK(draws[0].arguments[15] == 10.0f);
    CHECK(draws[0].arguments[18] == 1.0f);

    v.fillAngle = 0.0;
    draws = KeyFillHighlightDraws(ConfigureLayer(v), context);
    REQUIRE(draws.size() == 2);
    CHECK(draws[1].textureFunction == 67);
    CHECK(draws[1].arguments[0] == 10.0f);
    CHECK(draws[1].arguments[10] == 1.0f);  // the second lobe's curvature argument is 1

    v.global = true;
    CHECK_THROWS(KeyFillHighlightDraws(ConfigureLayer(v), context));
}

// get_pipeline_spec (0x18df57398): a non-zero blend byte of a texture function whose texture_function_info flags (+6) lack
// 8 becomes 63 when it is 1 or the draw state's +497 bit 0 is clear; lift_blend_function (0x18dd4a090) moves 3 and 63
// to the pipeline's blend (+23 bits 18..23) and leaves the fragment's 63. Texture function 53's flags are 0x0002.
TEST_CASE("the uber draw's blend: copy for blend 1, source-over in the pipeline for blend 3")
{
    // destIn (8): lift_blend_function's LABEL_4 for a texture function without flags bit 3.
    const UberBlend destIn = UberBlendOf(8, true, 0);
    CHECK(destIn.pipeline == 8);
    CHECK(destIn.fragment == 63);
    const UberBlend copy = UberBlendOf(1, true, 0x0002);
    CHECK(copy.fragment == 63);
    CHECK(copy.pipeline == 63);
    const UberBlend over = UberBlendOf(3, true, 0x0002);
    CHECK(over.fragment == 63);
    CHECK(over.pipeline == 3);
    const UberBlend off = UberBlendOf(3, false, 0x0002);
    CHECK(off.pipeline == 63);
    // lift_blend_function (0x18dd4a090) returns without lifting any blend above 0x19 but 61; get_pipeline_spec's pipeline
    // field is 0xFC0000 (63) before it: the compositing vibrant colour matrix's 43 stays in the fragment.
    const UberBlend vibrant = UberBlendOf(43, true, 0);
    CHECK(vibrant.fragment == 43);
    CHECK(vibrant.pipeline == 63);
    CHECK(UberBlendOf(43, false, 0).fragment == 63);
    CHECK_THROWS_AS(UberBlendOf(61, true, 0), std::logic_error);
    CHECK_THROWS_AS(UberBlendOf(5, true, 0x0002), std::logic_error);
    CHECK_THROWS_AS(UberBlendOf(0, true, 0x0002), std::logic_error);
    CHECK_THROWS_AS(UberBlendOf(3, true, 0x0008), std::logic_error);
}
