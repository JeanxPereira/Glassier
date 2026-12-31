// The regular glass as tvOS 24K312 starts it: a RegularBase and a default Highlights of its own, whose numbers are not the Mac's. The recipes
// whose schema starts from RegularBase take this one on Apple TV (Control Center's and the focus border's among them). Judged on the tvOS
// image: Glassier-Evidence\Tools\Glass\TvRecipeCases.py.
#include "RegularRecipeInternal.h"

#include "Material/Recipe/Defaults.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <numbers>

namespace Glassier::Material::Recipe {

namespace {

//@own: the values one after the other from `at`
template <typename T>
void Put(std::uint8_t* at, std::initializer_list<T> values) { std::memcpy(at, values.begin(), values.size() * sizeof(T)); }

//@own: a Color.Resolved?, nil without one
void PutColor(std::uint8_t* at, const ResolvedColor* color) {
    std::memset(at, 0, 16);
    if (color) std::memcpy(at, color, sizeof *color);
    at[16] = color ? 0 : 1;
}

// A number over the glass's short side, from (low, high) to (first, second), with no third point.
//@own: the 58 bytes of a ParameterScale of that case
template <typename T>
void PutScale(std::uint8_t* at, double low, double high, T first, T second) {
    Put(at, {low, high});
    Put(at + 16, {first, second});
    const std::size_t cell = 2 * sizeof(T);
    std::memset(at + 16 + cell, 0, 2 * cell);
    if (sizeof(T) == 8) at[40] = 1;
    else at[28] = 1;
    Store<std::uint16_t>(at, sizeof(T) == 8 ? 56 : 40, 513);
}

} // namespace

//@re D DesignLibrary sub_1DA44BBC8
void HighlightsDefaultTV(std::uint8_t* h, bool dark) {
    const DefaultsSettings& settings = SharedDefaultsSettings();
    std::memset(h, 0, 404);
    Put(h + 8, {settings.Byte4 != 1 ? std::bit_cast<float>(settings.Word0) : 1.2f, 1.0f, 0.4f});
    // The key's height and the fill's, over the glass's shorter side.
    PutScale(h + 24, 48.0, 166.0, 2.0, 3.0);
    PutScale(h + 88, 48.0, 166.0, 1.33, 2.0);
    const ResolvedColor grey = ResolvedSRGB(0.55f, 0.55f, 0.55f, 1.0f);
    for (const std::size_t at : {148u, 220u}) {
        if (dark) Put(h + at, {0.07f, 0.6f, 1.4f});
        else Put(h + at, {0.9f, 1.0f, 1.5f});
        PutColor(h + at + 12, nullptr);
        PutColor(h + at + 32, dark ? &grey : nullptr);
        PutColor(h + at + 52, nullptr);
    }
    PutScale(h + 312, 166.0, 201.3, std::numbers::pi / 3.0, std::bit_cast<double>(0x4000C152382D7365ull));   // 60 to 120 degrees
    Put(h + 376, {0.5, 0.7});
}

// The blur: over the short side, the edges it is inset by and the opacities. Frosted glass (2) has a radius of nothing.
//@re D DesignLibrary DesignLibrary_GlassRecipes_RegularBlurModifier_Schema_method5
void RegularBlurTV(Spec& spec, const ParametersContext& context) {
    const std::uint8_t* dimensions = context.Bytes + EnvironmentDimensions;
    const double minimum = Load<double>(dimensions, 0);
    const bool none = dimensions[25] == 1 || dimensions[8] == 1;
    const float half = none ? 24.0f : static_cast<float>(minimum * 0.5 >= 60.0 ? 60.0 : minimum * 0.5);
    const float over = static_cast<float>(minimum) + -24.0f;
    const float slow = (none ? 24.0f : over) / 156.0f, fast = none ? 0.4f : over / 60.0f;
    std::uint8_t* s = spec.Bytes;
    Put(s + 304, {1.0f, 1.0f, 0.45f, 0.2f, 0.05f});
    const float edges[4] = {-half, slow < 0.0f ? -4.0f : -(std::min(slow, 1.0f) * 26.0f + 4.0f), fast < 0.0f ? -4.0f : -(std::min(fast, 1.0f) * 6.0f + 4.0f), 0.0f};
    for (std::size_t i = 0; i < 4; ++i) {
        Store<float>(s, 324 + 8 * i, edges[i]);
        s[328 + 8 * i] = 0;
    }
    PutScale(s + 360, 24.0, 120.0, 4.0f, 8.0f);
    Store<std::uint32_t>(s, 404, 0);
    s[408] = 1;
    if (context.Bytes[ContextFrost] == 2) std::memset(s + 360, 0, 42);
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_RegularBase_Base_Schema_method5
void RegularBaseTVBase(Spec& spec, const ParametersContext& context, Seams& seams) {
    if (!InactiveDarkSpecularCondition(context)) {
        seams.Hit("RegularBase.Base on Apple TV (0x1DA47DA3C): the ungated looks");
        return;
    }
    const bool dark = context.Bytes[EnvironmentColorScheme] == 1;
    std::uint8_t* s = spec.Bytes;
    RegularBlurTV(spec, context);
    Store<std::uint64_t>(s, 0, std::bit_cast<std::uint32_t>(0.25f));
    Store<std::uint64_t>(s, 8, 0);

    std::uint8_t* shadow = s + SpecShadow;
    std::memset(shadow, 0, 282);
    Put(shadow, {0.4, 0.625, 40.0});
    PutScale(shadow + 24, 64.0, 160.0, 0.25f, dark ? 0.3f : 0.75f);
    Store<double>(shadow, 72, 24.0);
    Store<double>(shadow, 144, 8.0);
    if (dark) Put(shadow + 152, {0.0f, 0.5f, 1.0f});
    else Put(shadow + 152, {0.0f, 1.0f, 1.2f});
    const ResolvedColor under = ResolvedSRGB(0.0f, 0.0f, 0.0f, 0.05f);
    PutColor(shadow + 164, dark ? nullptr : &under);
    PutColor(shadow + 184, nullptr);
    PutColor(shadow + 204, nullptr);
    PutScale(shadow + 224, 64.0, 160.0, 0.0, 1.0);

    Put(s + SpecRefraction, {0.25, 0.0, 20.0, -0.8, -60.0, static_cast<double>(INFINITY), 0.125, -static_cast<double>(INFINITY), static_cast<double>(INFINITY), 0.2,
                             -static_cast<double>(INFINITY), static_cast<double>(INFINITY)});
    Store<float>(s, SpecRefraction + 96, 1.0f);

    std::uint8_t* bleed = s + SpecEdgeBleed;
    PutScale(bleed, 64.0, 160.0, 0.0f, dark ? 0.8f : 0.5f);
    Put(bleed + 48, {0.35, 0.35, 0.35, 120.0});
    if (dark) Put(bleed + 80, {0.0f, 0.5f, 1.0f});
    else Put(bleed + 80, {0.75f, 1.0f, 1.2f});
    for (const std::size_t at : {92u, 112u, 132u}) PutColor(bleed + at, nullptr);
    bleed[149] = dark ? 0 : 1;

    std::uint8_t* face = s + SpecFaceEffect;
    if (dark) Put(face, {1.0f, 0.12f, 0.6f, 1.08f});
    else Put(face, {1.0f, std::bit_cast<float>(0x3ECCCCCCu), 1.1f, 1.08f});
    const ResolvedColor fill = dark ? ResolvedSRGB(0.0f, 0.0f, 0.0f, 0.15f) : ResolvedSRGB(1.0f, 1.0f, 1.0f, 0.15f);
    PutColor(face + 16, &fill);
    PutColor(face + 36, nullptr);
    PutColor(face + 56, nullptr);
    Put(face + 76, {1.0f, 1.0f});

    HighlightsDefaultTV(s + SpecHighlights, dark);
    std::memset(s + SpecBlurFill, 0, 16);
    std::memset(s + SpecRingShadow, 0, 28);
    std::memset(s + 1216, 0, 56);

    Put(s + SpecIntelligence, {4.0f, 0.85f});
    for (const auto& [at, value] : {std::pair {1280u, 9.0}, std::pair {1344u, 20.0}, std::pair {1408u, -80.0}}) {
        Store<double>(s, at, value);
        s[at + 57] = 0;
    }
    std::uint8_t* aberration = s + SpecBackgroundAberrationLensing;
    std::memset(aberration, 0, 144);
    Put(aberration, {0.2, -0.25, 0.0, std::bit_cast<double>(0x3FAAF286BCA1AF28ull), std::bit_cast<double>(0x3FE1C71C71C71C72ull), -0.2, 0.0, std::bit_cast<double>(0xBFD0C152382D7365ull)});
    Store<float>(aberration, 64, 1.0f);

    std::uint8_t* lensing = s + SpecContentLensing;
    std::memset(lensing, 0, 48);
    if (context.Bytes[ContextContentEffect] >= 2) {
        Put(lensing, {16.0f, -16.0f, -3.3f, 6.6f, -5.0f});
        Store<double>(lensing, 24, std::numbers::pi / 2.0);
        Store<float>(lensing, 44, 1.0f);
    }
    std::memset(s + 1664, 0, 94);
    Store<std::uint64_t>(s, 1704, 0xFF0000000000ull);
    if (context.Bytes[ContextFrost] == 2) Store<float>(s, 700, 0.0f);
    std::memset(s + SpecSDRAdjustment, 0, 32);
    Store<float>(s, SpecSDRAdjustment, 1.2f);
    Store<float>(s, SpecSDRAdjustment + 8, 1.0f);
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_RegularBase_Adaptivity_Schema_method5
void RegularBaseTVAdaptivity(Spec& spec, const ParametersContext& context) {
    const bool dark = context.Bytes[EnvironmentColorScheme] == 1;
    const std::uint8_t frost = context.Bytes[ContextFrost];
    std::uint8_t* a = spec.Bytes + SpecAdaptivity;
    std::memset(a, 0, 78);
    if (frost == 0) {
        Put(a, {dark ? 0.0f : 0.35f, 1.0f, dark ? 0.15f : 0.1f, dark ? 0.2f : 0.15f});
        a[20] = 1;
        Store<std::uint16_t>(a, 28, 513);
    } else if (frost == 1 && !dark) {
        Put(a, {0.3f, 0.05f, 0.1f, 0.15f});
        a[20] = 1;
        Store<std::uint16_t>(a, 28, 513);
    }
    Put(a + 32, {0.12f, -0.6f, dark ? 0.8f : 1.1f, dark ? 0.6f : 0.45f});
    if (frost == 1 && dark) Store<float>(a, 36, -0.4f), Store<float>(a, 44, 0.8f);
    if (frost == 1 && !dark) Store<float>(a, 44, 0.3f);
    Put(a + 48, {0.4f, 0.95f, 0.3f, 0.18f, 0.05f, 0.0f, 0.01f});
    Store<std::uint16_t>(a, 76, 512);
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_RegularBase_Schema_method5
void RegularBaseTV(Spec& spec, const ParametersContext& context, Seams& seams) {
    RegularBaseTVBase(spec, context, seams);
    RegularBaseTVAdaptivity(spec, context);
    if ((context.Bytes[ContextFlags] & 0x20) != 0) Put(spec.Bytes + 308, {1.0f, 1.0f, 1.0f, 0.9f});
}

} // namespace Glassier::Material::Recipe
