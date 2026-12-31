// The Dock's glass (DesignLibrary's GlassRecipes.DockRecipe, 26B131), against the values read from its steps' asm
// (Glassier-Evidence Notes\System\Dock26B131.md section 5). NOT VERIFIED against Apple's machine code: no judge case exists for this recipe.
#include "Material/Recipe/DockRecipe.h"
#include <Glassier/Material/GlassRecipe.h>

#include <doctest/doctest.h>

#include <bit>
#include <cstdint>
#include <cstring>

using namespace Glassier::Material::Recipe;

namespace {

template <class T> T Load(const std::uint8_t* bytes, std::size_t at) {
    T value;
    std::memcpy(&value, bytes + at, sizeof value);
    return value;
}

ParametersContext DockContext(GlassAppearance appearance) {
    GlassConfiguration configuration;
    configuration.Variant = GlassVariant::Dock;
    configuration.Appearance = appearance;
    configuration.Width = 600.0;
    configuration.Height = 80.0;
    ParametersContext context;
    GlassContext(configuration, context);
    return context;
}

float F(const Spec& spec, std::size_t at) { return Load<float>(spec.Bytes, at); }
double D(const Spec& spec, std::size_t at) { return Load<double>(spec.Bytes, at); }

} // namespace

TEST_CASE("DockRecipe.Other, light: the gated looks (0x195F0DFE4)") {
    const ParametersContext context = DockContext(GlassAppearance::Light);
    Spec spec = DefaultSpec();
    Seams seams;
    DockRecipeOther(spec, context, seams);
    CHECK(seams.Reached.empty());
    CHECK(F(spec, 360) == 1.5f);
    CHECK(Load<std::uint64_t>(spec.Bytes, 368) == 0);
    CHECK(D(spec, 440) == -0.18);
    CHECK(D(spec, 416) == 0.08);
    CHECK(D(spec, 488) == 0.42);
    CHECK(D(spec, 464) == 0.13);
    CHECK(F(spec, 512) == 0.2f);
    CHECK(F(spec, 676) == std::bit_cast<float>(0x3E19999Au));
    CHECK(Load<std::uint64_t>(spec.Bytes, 680) == 0x3FA000003F666666ull);
    CHECK(F(spec, 688) == 1.0f);
    CHECK(F(spec, 700) == 0.0f);
    CHECK(spec.Bytes[704] == 0);
    CHECK(Load<std::uint64_t>(spec.Bytes, 1232) == 0x4000C152382D7365ull);
    CHECK(F(spec, 912) == std::bit_cast<float>(0x3F666666u));
    CHECK(std::memcmp(spec.Bytes + 908, spec.Bytes + 980, 69) == 0);
}

TEST_CASE("DockRecipe.Other, dark: the gated looks (0x195F0DE6C)") {
    const ParametersContext context = DockContext(GlassAppearance::Dark);
    Spec spec = DefaultSpec();
    Seams seams;
    DockRecipeOther(spec, context, seams);
    CHECK(seams.Reached.empty());
    CHECK(F(spec, 360) == 1.5f);
    CHECK(F(spec, 676) == std::bit_cast<float>(0x3D4CCCCDu));
    CHECK(Load<std::uint64_t>(spec.Bytes, 680) == 0x3FA000003F6B851Full);
    CHECK(Load<std::uint64_t>(spec.Bytes, 748) == 0x3F4000003F400000ull);
    CHECK(F(spec, 688) == 0.0f);
    CHECK(F(spec, 700) == std::bit_cast<float>(0x3CA3D70Au));
    CHECK(F(spec, 908) == 0.25f);
    CHECK(Load<std::uint64_t>(spec.Bytes, 912) == 0x3F99999A3F733333ull);
    CHECK(spec.Bytes[936] == 1);
    CHECK(spec.Bytes[956] == 1);
    CHECK(spec.Bytes[976] == 1);
    CHECK(std::memcmp(spec.Bytes + 908, spec.Bytes + 980, 69) == 0);
}

TEST_CASE("DockRecipe.ReducedTransparency: only the light gated look (0x195F0DA94)") {
    Seams seams;
    Spec light = DefaultSpec();
    DockRecipeReducedTransparency(light, DockContext(GlassAppearance::Light), seams);
    CHECK(Load<std::uint64_t>(light.Bytes, 676) == 0x3F6B851F3ECCCCCDull);
    CHECK(F(light, 688) == 1.0f);
    CHECK(F(light, 700) == std::bit_cast<float>(0x3DCCCCCDu));
    Spec dark = DefaultSpec();
    DockRecipeReducedTransparency(dark, DockContext(GlassAppearance::Dark), seams);
    CHECK(std::memcmp(dark.Bytes, DefaultSpec().Bytes, sizeof dark.Bytes) == 0);
}

TEST_CASE("DockRecipe.IncreasedContrast (0x195F0D818)") {
    Seams seams;
    Spec dark = DefaultSpec();
    DockRecipeIncreasedContrast(dark, DockContext(GlassAppearance::Dark), seams);
    CHECK(Load<std::uint64_t>(dark.Bytes, 676) == 0x3F2666663DCCCCCDull);
    CHECK(F(dark, 688) == 0.0f);
    CHECK(F(dark, 700) == std::bit_cast<float>(0x3E19999Au));
    CHECK(Load<std::uint64_t>(dark.Bytes, 772) == 0x3F4000003F400000ull);
    Spec light = DefaultSpec();
    DockRecipeIncreasedContrast(light, DockContext(GlassAppearance::Light), seams);
    CHECK(Load<std::uint64_t>(light.Bytes, 676) == 0x3F3333333E000000ull);
    CHECK(F(light, 688) == 1.0f);
    CHECK(F(light, 700) == std::bit_cast<float>(0x3DF5C28Fu));
    CHECK(Load<std::uint64_t>(light.Bytes, 772) == 0x3F4000003F400000ull);
}

TEST_CASE("ResolveGlass: the Dock's platter, light and dark, reaches no seam") {
    for (const GlassAppearance appearance : {GlassAppearance::Light, GlassAppearance::Dark}) {
        GlassConfiguration configuration;
        configuration.Variant = GlassVariant::Dock;
        configuration.Appearance = appearance;
        configuration.Width = 600.0;
        configuration.Height = 80.0;
        const ResolvedGlass glass = ResolveGlass(configuration);
        for (const auto& seam : glass.Seams.Reached) MESSAGE(seam);
        CHECK(glass.Seams.Reached.empty());
        CHECK_FALSE(glass.Layers.empty());
    }
}
