// The glass recipe's entry point: the BackgroundFilter's inputs, the layer extent, and the regular
// capsule end to end. The judged range is Glassier-Evidence\Tools\Glass\LayerExtentCases.py's,
// written into GlassierReferences\DesignLibrary\RegularRecipe\<Context>\LayerExtent.bin.
#include <doctest/doctest.h>

#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/RegularRecipe.h>
#include "Material/Recipe/ClearRecipe.h"
#include "Material/Recipe/ControlRecipe.h"
#include "Material/Recipe/MenuRecipe.h"
#include <Glassier/Material/NotificationCenterRecipe.h>
#include <Glassier/Material/SiriRecipe.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier::Material::Recipe;

namespace {

std::filesystem::path CasesDir() {
    return AppleResource("DesignLibrary/RegularRecipe");
}

const FilterInput* Find(const std::vector<FilterInput>& inputs, const std::string& key) {
    for (const FilterInput& input : inputs)
        if (key == input.Key) return &input;
    return nullptr;
}

} // namespace

// sub_195E9A96C: the clamp is the linear value of the face's sRGB-encoded white (+252), at least 1;
// none when byte 586 (the flags' third byte) has bit 5.
TEST_CASE("ClampLimit: linear face white, floored at one") {
    BackgroundFilterValue value{};
    float limit = 0.0f;
    const float two = 2.0f;
    std::memcpy(value.Bytes + 252, &two, 4);
    CHECK(ClampLimit(value, limit));
    CHECK(limit == std::pow(2.0f * 0.94787f + 0.052133f, 2.4f));
    const float half = 0.5f;
    std::memcpy(value.Bytes + 252, &half, 4);
    CHECK(ClampLimit(value, limit));
    CHECK(limit == 1.0f);
    value.Bytes[586] = 0x20;
    CHECK_FALSE(ClampLimit(value, limit));
}

// sub_195E9B5C4: the source sublayer first, the blur radius halved, the blur opacities scaled by the
// blur's opacity (+188), the clamp pair last.
TEST_CASE("BackgroundFilterInputs: the order and the scaled inputs") {
    BackgroundFilterValue value{};
    const float radius = 10.0f, opacity0 = 0.5f, opacity = 0.25f;
    std::memcpy(value.Bytes + 152, &radius, 4);
    std::memcpy(value.Bytes + 172, &opacity0, 4);
    std::memcpy(value.Bytes + 188, &opacity, 4);
    value.Bytes[92] = 1; // the shadow's fill color absent
    const std::vector<FilterInput> inputs = BackgroundFilterInputs(value);
    REQUIRE(inputs.size() == 71);
    CHECK(std::string(inputs.front().Key) == "inputSourceSublayerName");
    CHECK(std::string(inputs[1].Key) == "inputShadowOffset");
    CHECK(std::string(inputs[69].Key) == "inputClamp");
    CHECK(std::string(inputs[70].Key) == "inputClampPreserveHue");
    CHECK(Find(inputs, "inputBlurRadius")->Value[0] == 5.0);
    CHECK(Find(inputs, "inputBlurOpacity0")->Value[0] == double(0.5f * 0.25f));
    CHECK(Find(inputs, "inputShadowColorMatrixFillColor")->Type == FilterInput::Kind::NilColor);
}

// GlassLayerExtent (sub_195ED1078), on Apple's Parameters and on Glassier's, against the range Apple's
// function returned for Apple's Parameters, byte for byte.
TEST_CASE("GlassLayerExtent: judged on 26B131") {
    const std::filesystem::path root = CasesDir();
    if (root.empty()) {
        MESSAGE("GlassierReferences/DesignLibrary/RegularRecipe not found: run LayerExtentCases.py");
        return;
    }
    for (const char* name : {"CapsuleLight", "CapsuleDark"}) {
        const std::vector<std::uint8_t> expected = ReadAll(root / name / "LayerExtent.bin");
        const std::vector<std::uint8_t> apple = ReadAll(root / name / "05-DisableUncessaryLayers.out.bin");
        REQUIRE(expected.size() == 16);
        REQUIRE(apple.size() == ParametersSize);
        Parameters parameters{};
        std::memcpy(parameters.Bytes, apple.data(), ParametersSize);
        double range[2] = {};
        GlassLayerExtent(parameters, range[0], range[1]);
        CHECK(std::memcmp(range, expected.data(), 16) == 0);

        // The context the entry point builds is the one the judged cases ran on, but for the
        // features pointer (256).
        const std::vector<std::uint8_t> judged = ReadAll(root / name / "context.bin");
        GlassConfiguration configuration;
        configuration.Appearance = std::string(name) == "CapsuleDark" ? GlassAppearance::Dark : GlassAppearance::Light;
        configuration.Width = 120.0;
        configuration.Height = 44.0;
        ParametersContext context{};
        GlassContext(configuration, context);
        REQUIRE(judged.size() >= sizeof context.Bytes);
        std::memset(context.Bytes + 256, 0, 8);
        CHECK(std::memcmp(context.Bytes, judged.data(), sizeof context.Bytes) == 0);
        const ResolvedGlass glass = ResolveGlass(configuration);
        // Glassier's Parameters are Apple's but for the bytes the judged steps masked (stack padding).
        const std::vector<std::uint8_t> mask3 = ReadAll(root / name / "03-SpecToParameters.mask.bin");
        const std::vector<std::uint8_t> mask5 = ReadAll(root / name / "05-DisableUncessaryLayers.mask.bin");
        REQUIRE(mask3.size() == ParametersSize);
        REQUIRE(mask5.size() == ParametersSize);
        int differing = 0;
        for (std::size_t i = 0; i < ParametersSize; ++i)
            if (mask3[i] && mask5[i] && glass.Parameters.Bytes[i] != apple[i]) {
                ++differing;
                MESSAGE(name << " differs at " << i);
            }
        CHECK(differing == 0);
        CHECK(std::memcmp(&glass.Shape.ExtentLower, expected.data(), 8) == 0);
        CHECK(std::memcmp(&glass.Shape.ExtentUpper, expected.data() + 8, 8) == 0);
    }
}

// The light angle moved by the focus offset (sub_195EAB2B8), against Apple's function judged on the
// same doubles (re judge DesignLibrary 0x195EAB2B8 --runtime 1 --double angle --double x --double y).
TEST_CASE("LightAngleFocus: judged on 26B131") {
    const auto bits = [](double value) {
        std::uint64_t b;
        std::memcpy(&b, &value, 8);
        return b;
    };
    CHECK(bits(LightAngleFocus(0.0, 0.0, 0.0)) == 0x0000000000000000ull);
    CHECK(bits(LightAngleFocus(-0.7853981633974483, 0.3, 0.5)) == 0xbfd71f4362014834ull);
    CHECK(bits(LightAngleFocus(0.2, -0.7, -1.2)) == 0xbfd40fb3b9af5d3eull);
    CHECK(bits(LightAngleFocus(-0.7853981633974483, 1.0, 1.0)) == 0x3ff05616905f83b6ull);
}

namespace {

const LayerProperty* Property(const GlassLayer& layer, const char* name) {
    for (const LayerProperty& property : layer.Properties)
        if (property.Name == name) return &property;
    return nullptr;
}

double One(const GlassLayer& layer, const char* name) {
    const LayerProperty* property = Property(layer, name);
    REQUIRE_MESSAGE(property != nullptr, name);
    REQUIRE(property->Values.size() == 1);
    return property->Values[0];
}

void Dump(const ResolvedGlass& glass) {
    for (const GlassLayer& layer : glass.Layers) {
        std::cout << std::string(std::size_t(layer.Depth) * 2, ' ') << layer.Kind << ": " << layer.Detail << "\n";
        for (const LayerProperty& property : layer.Properties) {
            std::cout << std::string(std::size_t(layer.Depth) * 2 + 4, ' ') << property.Name << " =";
            for (double value : property.Values) std::cout << " " << value;
            std::cout << "\n";
        }
    }
    for (const std::string& seam : glass.Seams.Reached) std::cout << "seam: " << seam << "\n";
}

// The stack of the regular capsule, light or dark: the pass-through group holding the background
// group, the content group and the key-fill highlight group.
void CheckCapsuleStack(const ResolvedGlass& glass, bool dark) {
    const std::uint8_t* p = glass.Parameters.Bytes;
    const auto f32 = [p](std::size_t at) {
        float v;
        std::memcpy(&v, p + at, 4);
        return double(v);
    };
    const auto f64 = [p](std::size_t at) {
        double v;
        std::memcpy(&v, p + at, 8);
        return v;
    };
    REQUIRE(glass.Layers.size() == 9);
    const char* kinds[9] = {"SDFLayer.group(passThrough)", "GroupLayer", "SDFLayer.group(backdropLayer)",
                            "GroupLayer.outputSDF", "Filter.glassBackground", "GroupLayer",
                            "SDFLayer.group(content)", "GroupLayer", "SDFLayer.glassKeyFillHighlight"};
    const int depths[9] = {0, 1, 2, 3, 3, 1, 2, 1, 2};
    for (int i = 0; i < 9; ++i) {
        CHECK(glass.Layers[i].Kind == kinds[i]);
        CHECK(glass.Layers[i].Depth == depths[i]);
    }
    CHECK(glass.Recipe.Bytes[ResolvedRecipeColorScheme] == (dark ? 1 : 0));
    CHECK(One(glass.Layers[0], "ovalizationAmount") == 0.0);
    CHECK(One(glass.Layers[0], "mergeElements") == 0.0);
    CHECK(One(glass.Layers[1], "opacity") == f32(16));
    CHECK(One(glass.Layers[1], "blend.mode") == 0.0);
    // The content group: an empty .content group at the content opacity (Parameters +20).
    CHECK(One(glass.Layers[5], "opacity") == f32(20));
    CHECK(One(glass.Layers[5], "blend.mode") == 0.0);
    CHECK(One(glass.Layers[6], "layers") == 0.0);
    // The highlight group: gain the highlights' HDR (+488), the key YCC's color matrix, the max color
    // component max(HDR, 1), opacity 1.
    const GlassLayer& group = glass.Layers[7];
    CHECK(One(group, "opacity") == 1.0);
    CHECK(One(group, "gain") == f32(488));
    CHECK(One(group, "maxColorComponent") == std::max(f32(488), 1.0));
    const LayerProperty* matrix = Property(group, "blend.colorMatrix");
    REQUIRE(matrix != nullptr);
    REQUIRE(matrix->Values.size() == 20);
    const RecipeColorMatrix key = YCCColorMatrix(p + 488 + 56);
    for (int i = 0; i < 20; ++i) CHECK(matrix->Values[i] == double(key.M[i]));
    const GlassLayer& highlight = glass.Layers[8];
    CHECK(One(highlight, "inset") == f64(488 + 8));
    CHECK(One(highlight, "appliesDisplayAngle") == 0.0);
    CHECK(One(highlight, "curvature") == f64(488 + 40));
    const LayerProperty* keyColor = Property(highlight, "keyColor");
    REQUIRE(keyColor != nullptr);
    REQUIRE(keyColor->Values.size() == 5);
    CHECK(keyColor->Values[0] == 1.0);
    CHECK(keyColor->Values[3] == f32(488 + 24));
    CHECK(std::isnan(keyColor->Values[4]));
    // The features object's state is 1: the light angle is 0; the focus offset is 0.
    CHECK(One(highlight, "keyAngle") == f64(488 + 128));
    CHECK(One(highlight, "keyHeight") == f64(488 + 16));
    CHECK(One(highlight, "keySpread") == f64(488 + 32));
    CHECK(One(highlight, "keyAmount") == f64(488 + 48));
    CHECK(Property(highlight, "fillColor")->Values[3] == f32(488 + 144));
    CHECK(One(highlight, "fillAngle") == 3.141592653589793 + f64(488 + 248));
    CHECK(One(highlight, "fillHeight") == f64(488 + 136));
    CHECK(One(highlight, "fillSpread") == f64(488 + 152));
    CHECK(One(highlight, "fillAmount") == f64(488 + 168));
    CHECK(One(highlight, "diffuseHeightScale") == f32(488 + 256));
    CHECK(One(highlight, "diffuseSpreadScale") == f32(488 + 260));
    CHECK(One(highlight, "diffuseAmountScale") == f32(488 + 264));
    CHECK(glass.GlassBackground.size() == 71);
    CHECK(glass.GlassForeground.empty());
    CHECK(glass.Shape.Ovalization == 0.0f);
    CHECK(glass.Seams.Reached.empty());
}

} // namespace

// The regular capsule, light and dark, end to end.
// NOT VERIFIED: the selection. The context the entry point builds (flags 0x88183, options 4, base 1,
// subvariant tag 1, layers 0x7006035F, idiom 1, luminance 1, the features object's state 1) is
// a capture on 26A434;
// 26B131's selection of those values was not read. The Parameters from it are judged step by step
// (TestGlassRegularRecipe.cpp); the layer stack and the keys below follow from them.
TEST_CASE("ResolveGlass: regular capsule, light") {
    GlassConfiguration configuration;
    configuration.Width = 120.0;
    configuration.Height = 44.0;
    const ResolvedGlass glass = ResolveGlass(configuration);
    Dump(glass);
    CHECK(Find(glass.GlassBackground, "inputInnerRefractionAmount") != nullptr);
    CHECK(glass.Shape.CornerRadius == 22.0);
    CheckCapsuleStack(glass, false);
}

TEST_CASE("ResolveGlass: regular capsule, dark") {
    GlassConfiguration configuration;
    configuration.Appearance = GlassAppearance::Dark;
    configuration.Width = 120.0;
    configuration.Height = 44.0;
    const ResolvedGlass glass = ResolveGlass(configuration);
    CheckCapsuleStack(glass, true);
}

// The clear / tinted preference: GlassContext writes the configuration's ResolvedDiffusion at the Environment's field 24
// (184, the tag at 188) and the increased case's flag 0x1000000 (sub_195F3F8E0), so the context equals the judged one of
// RegularRecipeCases.py (whose Parameters TestGlassRegularRecipe checks step by step); the amount changes the glass.
TEST_CASE("ResolveGlass: the diffusion amount 0, 0.5 and 1 reach the recipe") {
    struct Row {
        const char* Folder;
        GlassAppearance Appearance;
        float Amount;
        bool IsCase;
    };
    const Row rows[] = {{"DiffusionAmount0Light", GlassAppearance::Light, 0.0f, false},
                        {"DiffusionAmount05Light", GlassAppearance::Light, 0.5f, false},
                        {"DiffusionAmount1Light", GlassAppearance::Light, 1.0f, false},
                        {"DiffusionAmount0Dark", GlassAppearance::Dark, 0.0f, false},
                        {"DiffusionAmount1Dark", GlassAppearance::Dark, 1.0f, false},
                        {"DiffusionIncreasedLight", GlassAppearance::Light, 1.0f, true},
                        {"DiffusionIncreasedDark", GlassAppearance::Dark, 1.0f, true}};
    const std::filesystem::path dir = CasesDir();
    for (const Row& row : rows) {
        INFO(row.Folder);
        GlassConfiguration configuration;
        configuration.Appearance = row.Appearance;
        configuration.Width = 120.0;
        configuration.Height = 44.0;
        configuration.Diffusion = GlassDiffusionValue{row.Amount, row.IsCase};
        ParametersContext context{};
        GlassContext(configuration, context);
        if (dir.empty() || !std::filesystem::exists(dir / row.Folder / "context.bin")) {
            Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/RegularRecipe/" << row.Folder << " is absent\n";
            continue;
        }
        const std::vector<std::uint8_t> judged = ReadAll(dir / row.Folder / "context.bin");
        REQUIRE(judged.size() >= sizeof context.Bytes);
        // The features pointer (256..263) is the process's own.
        for (std::size_t i = 0; i < sizeof context.Bytes; ++i)
            if (i < 256 || i >= 264) CHECK_MESSAGE(context.Bytes[i] == judged[i], "context byte " << i);
    }

    const auto blurFill = [](float amount, GlassAppearance appearance) {
        GlassConfiguration configuration;
        configuration.Appearance = appearance;
        configuration.Width = 120.0;
        configuration.Height = 44.0;
        configuration.Diffusion = GlassDiffusionValue{amount, false};
        const ResolvedGlass glass = ResolveGlass(configuration);
        CHECK(glass.Seams.Reached.empty());
        for (const std::string& seam : glass.Seams.Reached) INFO(seam);
        std::vector<std::uint8_t> bytes(glass.Parameters.Bytes, glass.Parameters.Bytes + ParametersSize);
        return bytes;
    };
    for (const GlassAppearance appearance : {GlassAppearance::Light, GlassAppearance::Dark}) {
        const std::vector<std::uint8_t> none = blurFill(0.0f, appearance);
        const std::vector<std::uint8_t> half = blurFill(0.5f, appearance);
        const std::vector<std::uint8_t> full = blurFill(1.0f, appearance);
        CHECK(none != half);
        CHECK(full != half);
        CHECK(none != full);
    }
}

// SwiftUI's ShapeMetrics over a glass's elements (GlassSizeShapeMetrics, the closure of GlassEffectContextState): the
// smallest short side, the short side of the largest area, the largest long side; none when there is no element.
TEST_CASE("GlassShapeMetricsOf: the smallest short side and the short side of the largest area reach the context") {
    const GlassShapeSize sizes[] = {{30.0, 28.0}, {100.0, -36.0}, {44.0, 31.0}};
    const std::optional<GlassShapeMetrics> metrics = GlassShapeMetricsOf(sizes);
    REQUIRE(metrics.has_value());
    CHECK(metrics->MinimumDistance == 28.0);
    CHECK(metrics->MinimumDistanceOfLargestArea == 36.0);
    CHECK(metrics->MaximumDistance == 100.0);
    CHECK_FALSE(GlassShapeMetricsOf({}).has_value());

    GlassConfiguration configuration;
    configuration.Width = 30.0;
    configuration.Height = 28.0;
    configuration.Metrics = metrics;
    ParametersContext context{};
    GlassContext(configuration, context);
    double minimum = 0.0, largest = 0.0;
    std::memcpy(&minimum, context.Bytes + 136, 8);
    std::memcpy(&largest, context.Bytes + 152, 8);
    CHECK(minimum == 28.0);
    CHECK(largest == 36.0);
}

// BackgroundFilter.sdfBackdropMargin (sub_195E9AA24), the backdrop layer's marginWidth SwiftUI sets (SDFStyle.Group.margin,
// GraphicsFilter case 22): judged by Glassier-Evidence\Tools\Glass\BackdropMarginCases.py on the BackgroundFilter value each
// configuration resolves to (GLASSIER_MARGIN_CASES writes them), with GlassMaterialProvider.Defaults as a customer install has
// them; the judged margins in GlassierReferences\DesignLibrary\BackdropMargin\<case>.txt.
TEST_CASE("BackgroundFilterSdfBackdropMargin: judged on 26B131") {
    struct Case {
        const char* name;
        GlassConfiguration configuration;
    };
    std::vector<Case> cases;
    const auto add = [&](const char* name, GlassAppearance appearance, std::optional<ResolvedColor> tint, std::optional<float> diffusion) {
        GlassConfiguration c;
        c.Width = 120.0;
        c.Height = 44.0;
        c.Appearance = appearance;
        c.Tint = tint;
        if (diffusion) c.Diffusion = {*diffusion, false};
        cases.push_back({name, c});
    };
    add("CapsuleLight", GlassAppearance::Light, std::nullopt, std::nullopt);
    add("CapsuleDark", GlassAppearance::Dark, std::nullopt, std::nullopt);
    add("TintedLight", GlassAppearance::Light, ResolvedSRGB(0.0f, 0.478f, 1.0f, 1.0f), std::nullopt);
    add("TintedDark", GlassAppearance::Dark, ResolvedSRGB(0.0f, 0.478f, 1.0f, 1.0f), std::nullopt);
    add("Diffusion05Light", GlassAppearance::Light, std::nullopt, 0.5f);
    add("Diffusion1Dark", GlassAppearance::Dark, std::nullopt, 1.0f);

    const char* write = std::getenv("GLASSIER_MARGIN_CASES");
    std::filesystem::path apple = CasesDir();
    if (!apple.empty()) apple = apple.parent_path() / "BackdropMargin";
    int judged = 0;
    for (const Case& c : cases) {
        const ResolvedGlass glass = ResolveGlass(c.configuration);
        BackgroundFilterValue value = glass.Background;
        const std::uint8_t* features = nullptr;
        std::memcpy(&features, value.Bytes + 592, sizeof features);
        REQUIRE(features != nullptr);
        const double margin = BackgroundFilterSdfBackdropMargin(value);
        CHECK(margin >= 0.0);
        std::cout << "backdrop margin " << c.name << ": " << margin << "\n";
        if (write != nullptr) {
            std::filesystem::create_directories(write);
            std::ofstream out(std::filesystem::path(write) / (std::string(c.name) + ".bin"), std::ios::binary);
            out.write(reinterpret_cast<const char*>(value.Bytes), 592);
            out.write(reinterpret_cast<const char*>(features), 48);
        }
        if (apple.empty()) continue;
        std::ifstream in(apple / (std::string(c.name) + ".txt"));
        std::string valueHex, marginHex;
        if (!(in >> valueHex >> marginHex)) continue;
        std::string ours;
        char hex[3];
        for (std::size_t i = 0; i < 592; ++i) {
            std::snprintf(hex, sizeof hex, "%02x", value.Bytes[i]);
            ours += hex;
        }
        for (std::size_t i = 0; i < 48; ++i) {
            std::snprintf(hex, sizeof hex, "%02x", features[i]);
            ours += hex;
        }
        if (ours != valueHex) {
            Unverified() << "NOT VERIFIED: the backdrop margin of " << c.name << " was judged on another value\n";
            continue;
        }
        const std::uint64_t bits = std::stoull(marginHex, nullptr, 16);
        double expected = 0.0;
        std::memcpy(&expected, &bits, sizeof expected);
        CHECK_MESSAGE(margin == expected, c.name << ": " << margin << " against " << expected);
        ++judged;
    }
    if (judged != static_cast<int>(cases.size()))
        Unverified() << "NOT VERIFIED: " << cases.size() - judged << " backdrop margins have no judged result\n";
}

TEST_CASE("Spotlight's window glass: size large for any shape, no shadow, no seam left") {
    using namespace Glassier::Material::Recipe;
    for (const GlassAppearance appearance : {GlassAppearance::Light, GlassAppearance::Dark}) {
        GlassConfiguration bar;
        bar.Appearance = appearance, bar.Width = 640.0, bar.Height = 56.0, bar.CornerRadius = 28.0;
        bar.Metrics = GlassSizeLarge, bar.Options = GlassOptionExcludeShadow;
        GlassConfiguration window = bar;
        window.Height = 430.0;
        const ResolvedGlass a = ResolveGlass(bar), b = ResolveGlass(window);
        for (const auto& seam : a.Seams.Reached) MESSAGE(seam);
        CHECK(a.Seams.Reached.empty());
        CHECK(std::memcmp(a.Parameters.Bytes, b.Parameters.Bytes, sizeof a.Parameters.Bytes) == 0);
    }
}
