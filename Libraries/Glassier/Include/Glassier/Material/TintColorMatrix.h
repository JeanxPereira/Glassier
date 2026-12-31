#pragma once

#include <Glassier/Material/GlassRecipe.h>

#include <cstdint>

// The color matrix of a tinted glass (DesignLibrary sub_195EBADE8, 26B131): the 80-byte _ColorMatrix
// the tint group's construction (sub_195EB6510) asks for, from the color scheme, the style flags, the
// tint recipe, the features object, the tint color and the tinting opacity.
namespace Glassier::Material::Recipe {

// The 11-byte tint recipe the function reads through x2: a u64 at 0, a u16 at 8, a u8 flag at 10.
// The regular glass's is (0, 0, 1). With the flag 0 the value's low four bytes are a float and its
// byte 4 a switch.
struct TintRecipe {
    std::uint64_t Value;
    std::uint16_t Half;
    std::uint8_t Flag;
};

// `dark` the ColorScheme (x0 points at its byte: light 0, dark 1). `styleFlags` x1: bit 0 the
// context flags' bit 1, bit 1 their bit 2, bit 2 their bit 24. `features` the features object
// (byte +16 its state: 0, 1, or 2 to ask the Defaults), or null to ask the Defaults. `color` the
// tint as Color.Resolved (linear components), `platter` the tinting opacity.
RecipeColorMatrix GlassTintColorMatrix(bool dark, std::uint32_t styleFlags, const TintRecipe& recipe,
                                       const std::uint8_t* features, ResolvedColor color, float platter);

} // namespace Glassier::Material::Recipe
