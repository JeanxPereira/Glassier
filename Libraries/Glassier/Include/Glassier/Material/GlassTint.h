#pragma once

#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/TintColorMatrix.h>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// The tinted glass on the recipe's side (Glassier-Evidence Notes/DesignLibrary/GlassTint.md, 26B131): the tint recipe the
// Resolved keeps at its field 0x2C, the container's tint table that becomes the Resolved's tints, and the two small
// readers the tint group calls.
namespace Glassier::Material::Recipe {

// __Variant.Role's word (the payload case mix is a heap pointer; the 25 empty cases are 0..24 in the field descriptor's
// order at 0x195fe4268: regular 0, identity 1, clear 2, dock 3, appIcons 4, widgets 5, text 6, avplayer 7, facetime 8,
// controlCenter 9, ...).
inline constexpr std::uint64_t kGlassRoleRegular = 0;
inline constexpr std::uint64_t kGlassRoleClear = 2;
inline constexpr std::uint64_t kGlassRoleText = 6;

// The Role of a configuration's variant.
std::uint64_t GlassRoleOf(GlassVariant variant);

// sub_195E746D8: the tint recipe of a glass whose __Variant has the Role `role` and default properties and options.
// `features` the features object (byte +16 its state), or null to ask the Defaults. Throws std::logic_error for the Role
// text (6), whose value is read from the variant's own properties (not modelled here).
TintRecipe GlassTintRecipeOf(std::uint64_t role, const std::uint8_t* features);

// sub_195E75844: GlassMaterialProvider's own tint recipe for its __Variant of the Role `role` with default properties and
// options: (4, 0, 1) for 9, (5, 0, 1) for 14, (3, 0, 1) otherwise.
TintRecipe GlassProviderTintRecipe(std::uint64_t role);

// The features object the glass resolves with (sub_195F40FEC), its 48 bytes.
const std::uint8_t* GlassFeaturesBytes();

// GlassMaterialProvider(.regular).resolveAdaptiveColor (0x195f496a0): the colour matrix of an adaptive colour, the tint
// matrix of `color` (linear, its alpha kept) with style flags 0, the provider's recipe, the features object and the tinting
// opacity 1. The caller makes it Material.ForegroundStyle.colorMatrix(backdropAware: true).
RecipeColorMatrix GlassAdaptiveColorMatrix(bool dark, ResolvedColor color);

// GlassMaterialProvider(.regular).resolveForegroundStyle(level:in:) (0x195f489f8) for text and symbols, where the content's prominence is
// standard: what a hierarchical level (0 primary to 4 quinary) does to the glass behind it, wherever the content covers it. Made
// Material.ForegroundStyle.colorMatrix(backdropAware: true, maxColorComponent: 1, preservesHue: false).
RecipeColorMatrix GlassLevelColorMatrix(bool dark, int level, bool increasedContrast = false);

// GlassContainerResolvedTintConfig.updateRemainingTints' closure (SwiftUICore 0x190ee2184) over a container's entries in
// order: an entry's tint (a resolved colour, its headroom none) finds an equal element of the table (RGBA exactly, the
// headroom NaN-aware) or appends one whose tags are 1 << its index (0 from 64 on); `entryTags` gets each entry's tags (0 for
// an untinted entry), the _ShapeSet tag its path carries (GlassEffectAnimatedPathSet.updateValue, +40).
std::vector<GlassTintElement> ContainerTintTable(std::span<const std::optional<ResolvedColor>> tints,
                                                 std::vector<std::uint64_t>& entryTags);

// sub_195F3F89C: the tint matrix's style flags from the context's flags: bit 1 gives 1, bit 2 gives 2, | 4 with 0x1000000.
std::uint32_t GlassTintStyleFlags(std::uint64_t flags);

// sub_195F41848: the Defaults settings' word 0 (+144) unless their byte 4 (+148) is 1, then 1.2 (no observer: a customer
// install's settings, read plainly).
float GlassTintMaxColorComponent();

} // namespace Glassier::Material::Recipe
