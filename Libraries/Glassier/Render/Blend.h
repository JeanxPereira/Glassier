#pragma once

// The fixed-function blend get_pipeline_descriptor sets for a lifted blend function, from blend_function_info
// (Glassier-Evidence Notes/QuartzCore/RenderContext26B131.md, sections The fixed-function setup and The table).

#include <cstdint>
#include <optional>

namespace Glassier::Render {

// Operations and factors are MTLBlendOperation and MTLBlendFactor numbers; the write mask is Vulkan's (R 1, G 2, B 4, A 8).
struct BlendFunction {
    bool enabled = false;
    std::uint8_t colorOperation = 0, sourceColor = 0, destinationColor = 0;
    std::uint8_t alphaOperation = 0, sourceAlpha = 0, destinationAlpha = 0;
    std::uint8_t writeMask = 0xF;
};

// 63: blending off; 1..25: the entry's setup; none for a function that stays in the fragment function.
std::optional<BlendFunction> BlendFunctionOf(std::uint8_t function);

// blend_function_info's first byte (the flags lift_blend_function reads) for any of the 64 functions.
std::uint8_t BlendFunctionFlags(std::uint8_t function);

} // namespace Glassier::Render
