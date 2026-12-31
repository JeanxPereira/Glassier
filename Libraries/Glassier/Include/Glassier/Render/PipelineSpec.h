#pragma once

// The key a pipeline is made and cached under (D10), and the blend get_pipeline_spec and lift_blend_function put in it
// (Glassier-Evidence Notes/QuartzCore/RenderContext26B131.md, section Pipeline Spec and blend functions).

#include <Glassier/Render/Kernel.h>
#include <Glassier/Render/Types.h>

#include <cstddef>
#include <cstdint>

namespace Glassier::Render {

struct PipelineSpec {
    KernelId kernel = 0;
    std::uint16_t targetFormat = 0;
    std::uint8_t blendFunction = 63; // the pipeline's (fixed-function) blend; 63 for none
    std::uint8_t fragmentBlend = 0;  // the blend the fragment function computes; 63 for none
    std::uint8_t variant = 0;        // the glass background's E = 1, R = 2, C = 4
    std::uint8_t attachments = 1;    // 2 for a pass with a borrowed attachment
    // The layer graph's uber function (KernelSpecialization::UberFixed): the texture function, the image count and each
    // image's function (the fragment Spec's +14 low byte, tex_image_count, the image records' bits 0..5).
    std::uint8_t uberTexture = 0, uberImages = 0, uberImage0 = 0, uberImage1 = 0;
    std::uint8_t zero[4] {};
};
static_assert(sizeof(PipelineSpec) == 16);

bool operator==(const PipelineSpec& a, const PipelineSpec& b);
struct PipelineSpecHash {
    std::size_t operator()(const PipelineSpec& spec) const;
};

// The blend function the key holds for the draw state's blend byte (+496), its +497 bit 0 and the texture function's flags.
std::uint8_t KeyBlendFunction(std::uint8_t blend, bool blended, std::uint16_t functionFlags);

struct LiftedBlend {
    std::uint8_t fragment = 63, pipeline = 63;
};
// Whether the blend becomes fixed-function state: lifted gives {63, function}, kept in the fragment {function, 63}.
// `borrowedIndex` is a borrowed attachment index other than 0, `hdrScale` the Spec's +18 bit 3, `uberBits` its +14 bits 16..18.
LiftedBlend LiftBlendFunction(std::uint8_t function, std::uint16_t functionFlags, PixelFormat target, bool borrowedIndex,
                              bool hdrScale, std::uint8_t uberBits);

PipelineSpec PipelineSpecOf(KernelId kernel, PixelFormat target, std::uint8_t blend, bool blended, std::uint8_t attachments);

} // namespace Glassier::Render
