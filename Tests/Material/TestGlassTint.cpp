// The tinted glass's recipe side (Glassier-Evidence Notes/DesignLibrary/GlassTint.md, 26B131): the tint recipe
// (sub_195E746D8) against Apple's function judged on the same inputs (TintRecipeCases.py, GlassierReferences\DesignLibrary\
// Tint\TintRecipe.txt: the Role word, the features, the 11 bytes), the container's tint table (SwiftUICore
// GlassContainerResolvedTintConfig's closure 0x190ee2184), and the tint group the composer builds (sub_195EB6510).
#include <doctest/doctest.h>

#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/GlassTint.h>

#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"

using namespace Glassier::Material::Recipe;

namespace {

std::filesystem::path TintRecipeCasesFile() {
    return AppleResource("DesignLibrary/Tint/TintRecipe.txt");
}

std::uint64_t Load64(const std::uint8_t* at) {
    std::uint64_t value = 0;
    std::memcpy(&value, at, sizeof value);
    return value;
}

const GlassLayer* FindLayer(const ResolvedGlass& glass, const std::string& kind, std::size_t from = 0) {
    for (std::size_t i = from; i < glass.Layers.size(); ++i)
        if (glass.Layers[i].Kind == kind) return &glass.Layers[i];
    return nullptr;
}

const LayerProperty* FindProperty(const GlassLayer& layer, const std::string& name) {
    for (const LayerProperty& property : layer.Properties)
        if (property.Name == name) return &property;
    return nullptr;
}

} // namespace

TEST_CASE("GlassTintRecipeOf: judged on 26B131") {
    const std::filesystem::path file = TintRecipeCasesFile();
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/DesignLibrary/Tint/TintRecipe.txt not found: run TintRecipeCases.py\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        std::string role, features, bytes;
        fields >> role >> features >> bytes;
        std::uint8_t object[48] = {};
        const std::uint8_t* featuresObject = nullptr;
        if (features != "null") {
            object[16] = static_cast<std::uint8_t>(std::stoi(features));
            featuresObject = object;
        }
        const TintRecipe recipe = GlassTintRecipeOf(std::stoull(role), featuresObject);
        std::uint8_t got[11];
        std::memcpy(got, &recipe.Value, 8);
        std::memcpy(got + 8, &recipe.Half, 2);
        got[10] = recipe.Flag;
        std::string hex;
        for (std::uint8_t b : got) {
            static const char* digits = "0123456789abcdef";
            hex += digits[b >> 4];
            hex += digits[b & 15];
        }
        INFO(line);
        CHECK(hex == bytes);
        ++cases;
    }
    CHECK(cases > 0);
}

TEST_CASE("ContainerTintTable: equal tints share a bit, untinted entries have none") {
    const ResolvedColor blue = ResolvedSRGB(0.0f, 122.0f / 255.0f, 1.0f, 1.0f);
    const ResolvedColor red = ResolvedSRGB(1.0f, 0.0f, 0.0f, 1.0f);
    const std::vector<std::optional<ResolvedColor>> entries = {std::nullopt, blue, red, blue};
    std::vector<std::uint64_t> tags;
    const std::vector<GlassTintElement> table = ContainerTintTable(entries, tags);
    REQUIRE(table.size() == 2);
    CHECK(table[0].Tags == 1);
    CHECK(table[1].Tags == 2);
    CHECK(std::isnan(table[0].Headroom));
    REQUIRE(tags.size() == 4);
    CHECK(tags[0] == 0);
    CHECK(tags[1] == 1);
    CHECK(tags[2] == 2);
    CHECK(tags[3] == 1);
}

TEST_CASE("ResolveGlass: a tinted capsule resolves with the tint group") {
    GlassConfiguration configuration;
    configuration.Width = 120.0;
    configuration.Height = 28.0;
    configuration.Tint = ResolvedSRGB(0.0f, 122.0f / 255.0f, 1.0f, 1.0f);
    const ResolvedGlass glass = ResolveGlass(configuration);
    for (const std::string& seam : glass.Seams.Reached) CHECK_MESSAGE(seam.rfind("Tint", 0) != 0, seam);
    CHECK_FALSE(glass.GlassBackground.empty());
    // hasTintedElements raises flag 0x40000.
    CHECK((Load64(glass.Recipe.Bytes + ResolvedRecipeFlags) & 0x40000) != 0);

    const GlassLayer* group = FindLayer(glass, "SDFLayer.group(compositing)");
    REQUIRE(group != nullptr);
    const GlassLayer* element = FindLayer(glass, "GroupLayer.tint");
    REQUIRE(element != nullptr);
    const LayerProperty* matrix = FindProperty(*element, "blend.backdropAwareColorMatrix");
    REQUIRE(matrix != nullptr);
    CHECK(matrix->Values.size() == 20);
    const LayerProperty* filter = FindProperty(*element, "shapeFilter");
    REQUIRE(filter != nullptr);
    CHECK(filter->Values[0] == 1.0);
    const LayerProperty* maxComponent = FindProperty(*element, "maxColorComponent");
    REQUIRE(maxComponent != nullptr);
    CHECK(maxComponent->Values[0] == doctest::Approx(1.2f));
    const GlassLayer* gradient = FindLayer(glass, "SDFLayer.gradient");
    REQUIRE(gradient != nullptr);
    const LayerProperty* distances = FindProperty(*gradient, "distances");
    REQUIRE(distances != nullptr);
    REQUIRE(distances->Values.size() == 3);
    CHECK(distances->Values[0] == -1.0);
    CHECK(distances->Values[1] == 0.0);
    CHECK(distances->Values[2] == 10.0);
    const GlassLayer* mask = FindLayer(glass, "GroupLayer.destIn");
    REQUIRE(mask != nullptr);
    CHECK(FindProperty(*mask, "blend.mode")->Values[0] == 22.0);

    // The matrix is GlassTintColorMatrix of the tint with the regular glass's recipe (0, 0, 1).
    std::uint8_t features[48] = {};
    features[16] = 1;
    const RecipeColorMatrix expected =
        GlassTintColorMatrix(false, GlassTintStyleFlags(Load64(glass.Recipe.Bytes + ResolvedRecipeFlags)), TintRecipe{0, 0, 1},
                             features, *configuration.Tint, 1.0f);
    for (int i = 0; i < 20; ++i) CHECK(matrix->Values[i] == expected.M[i]);
}

TEST_CASE("ResolveGlass: a container's untinted shape carries the container's tint table and the same glass inputs") {
    const ResolvedColor blue = ResolvedSRGB(0.0f, 122.0f / 255.0f, 1.0f, 1.0f);
    GlassConfiguration tinted;
    tinted.Width = 60.0;
    tinted.Height = 28.0;
    tinted.Tint = blue;
    tinted.Tints = {GlassTintElement{1, blue, std::nanf("")}};
    GlassConfiguration plain = tinted;
    plain.Tint.reset();
    const ResolvedGlass a = ResolveGlass(tinted);
    const ResolvedGlass b = ResolveGlass(plain);
    REQUIRE(a.GlassBackground.size() == b.GlassBackground.size());
    CHECK(FindLayer(b, "GroupLayer.tint") != nullptr);
}
