// The tinted glass on the recipe's side (Glassier-Evidence Notes/DesignLibrary/GlassTint.md, 26B131).
#include "Material/Recipe/Defaults.h"
#include <Glassier/Material/GlassTint.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

namespace Glassier::Material::Recipe {

// MacGlassButtonGlass builds the regular or the clear glass; DesignLibrary's __Variant.Role names them regular (0) and
// clear (2).
//@own: the configuration's two variants to __Variant.Role's words
std::uint64_t GlassRoleOf(GlassVariant variant) {
    return variant == GlassVariant::Clear ? kGlassRoleClear : kGlassRoleRegular;
}

// The default __Variant of the Roles 5 and 4 against self's gives (2, 0, 1); 6 (2, 0x...) from self's properties; 9
// (4, 0, 1); 2 (the removed options equal and the feature on, 0, 1), the feature the features byte (0 off, 1 on) or, for
// null or 2, the Defaults' byte +156 bit 0 (no observer); any other Role (0, 0, 1).
//@re D DesignLibrary sub_195E746D8
TintRecipe GlassTintRecipeOf(std::uint64_t role, const std::uint8_t* features) {
    if (role == 5 || role == 4) return {2, 0, 1};
    if (role == kGlassRoleText) throw std::logic_error("GlassTintRecipeOf: the text Role reads its own properties");
    if (role == 9) return {4, 0, 1};
    if (role == kGlassRoleClear) {
        bool on;
        if (features == nullptr || features[16] == 2) {
            on = (SharedDefaultsSettings().Byte12 & 1) != 0;
        } else {
            on = features[16] != 0;
        }
        return {on ? 1u : 0u, 0, 1};
    }
    return {0, 0, 1};
}

// The default __Variant properties and options of the Role 9 against self's give 4, of the Role 14 give 5; anything else 3.
// The result's Half is 0 and its Flag 1.
//@re D DesignLibrary sub_195E75844
TintRecipe GlassProviderTintRecipe(std::uint64_t role) {
    if (role == 9) return {4, 0, 1};
    if (role == 14) return {5, 0, 1};
    return {3, 0, 1};
}

// The call at 0x195f49a14: x0 the colour scheme, x1 0, x2 sub_195E75844's recipe, x3 the provider's features, s0..s3 the
// colour's components unchanged, s4 1.0 (FMOV S4, #1.0).
//@re D DesignLibrary sub_195F496A0
RecipeColorMatrix GlassAdaptiveColorMatrix(bool dark, ResolvedColor color) {
    return GlassTintColorMatrix(dark, 0, GlassProviderTintRecipe(kGlassRoleRegular), GlassFeaturesBytes(), color, 1.0f);
}

// The role neither a fill nor a separator, the variant's word 0 (sub_195F41940 then answers with the Defaults' byte 12): the colour moves by
// the level's amount, or, without the byte, goes all the way at the level's opacity.
//@re D DesignLibrary sub_195F42084
RecipeColorMatrix GlassLevelColorMatrix(bool dark, int level, bool increasedContrast) {
    constexpr float kDark[] = {0.95f, 0.3f, 0.2f, 0.15f, 0.15f}, kLight[] = {1.0f, 0.4f, 0.3f, 0.25f, 0.25f};
    float amount = (dark ? kDark : kLight)[std::clamp(level, 0, 4)];
    if (increasedContrast && level > 0) amount += 0.12f;
    const bool moves = (SharedDefaultsSettings().Byte12 & 1) != 0;
    const float offset = (dark ? 1.0f : -1.0f) * (moves ? amount : 1.0f);
    return {{1.0f, 0.0f, 0.0f, 0.0f, offset, 0.0f, 1.0f, 0.0f, 0.0f, offset, 0.0f, 0.0f, 1.0f, 0.0f, offset, 0.0f, 0.0f, 0.0f, moves ? 1.0f : amount, 0.0f}};
}

//@re D SwiftUICore _$s7SwiftUI32GlassContainerResolvedTintConfigV20updateRemainingTints8resolved10updatedIDs3envyAA0cD0O0E7StorageV_ShyAI5EntryV7ModelIDOGAA17EnvironmentValuesVtFyAMXEfU_
std::vector<GlassTintElement> ContainerTintTable(std::span<const std::optional<ResolvedColor>> tints,
                                                 std::vector<std::uint64_t>& entryTags) {
    std::vector<GlassTintElement> table;
    entryTags.assign(tints.size(), 0);
    for (std::size_t entry = 0; entry < tints.size(); ++entry) {
        if (!tints[entry]) continue;
        const ResolvedColor& c = *tints[entry];
        const float headroom = std::numeric_limits<float>::quiet_NaN();
        std::uint64_t tags = table.size() < 64 ? 1ull << table.size() : 0;
        bool found = false;
        for (std::size_t i = 0; i < table.size(); ++i) {
            const GlassTintElement& e = table[i];
            if (e.Color.Red != c.Red || e.Color.Green != c.Green || e.Color.Blue != c.Blue || e.Color.Opacity != c.Opacity)
                continue;
            const bool same = std::isnan(e.Headroom) ? std::isnan(headroom) : e.Headroom == headroom;
            if (!same) continue;
            tags = i <= 0x3F ? 1ull << i : 0;
            found = true;
            break;
        }
        if (!found) table.push_back(GlassTintElement{tags, c, headroom});
        entryTags[entry] = tags;
    }
    return table;
}

//@re D DesignLibrary sub_195F3F89C
std::uint32_t GlassTintStyleFlags(std::uint64_t flags) {
    std::uint32_t style = 0;
    if ((flags & 2) != 0) style |= 1;
    if ((flags & 4) != 0) style |= 2;
    if ((flags & 0x1000000) != 0) style |= 4;
    return style;
}

//@re D DesignLibrary sub_195F41848
float GlassTintMaxColorComponent() {
    const DefaultsSettings& settings = SharedDefaultsSettings();
    if (settings.Byte4 == 1) return std::bit_cast<float>(0x3F99999Au);
    return std::bit_cast<float>(settings.Word0);
}

} // namespace Glassier::Material::Recipe
