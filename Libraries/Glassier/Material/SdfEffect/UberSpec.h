#pragma once

// The blend of an uber draw, as QuartzCore 26B131 shares it between the fragment program and the pipeline.

#include <cstdint>

namespace Glassier::Material::SdfEffect {

// The blend of an uber draw: the fragment spec's (fc_blend_function) and the pipeline's (blend_function_info's entry the
// colour attachment takes, 63 none).
struct UberBlend {
    std::uint8_t fragment = 63;
    std::uint8_t pipeline = 63;
};

// get_pipeline_spec's blend for the draw state's blend byte (+496), its +497 bit 0 (`blendingEnabled`) and the texture
// function's texture_function_info flags (+6), then lift_blend_function's lift of 3 and 63 into the pipeline. Throws
// std::logic_error for flags with bit 3 and for blends whose path through lift_blend_function is not read (any other
// than 1, 3 and 63 as get_pipeline_spec leaves them).
UberBlend UberBlendOf(std::uint8_t blend, bool blendingEnabled, std::uint16_t textureFunctionFlags);

}  // namespace Glassier::Material::SdfEffect
