#include "Render/Blend.h"
#include <Glassier/Render/PipelineSpec.h>

#include <cstring>

namespace Glassier::Render {

//@own: D10: two Specs are one pipeline when their 16 bytes are
bool operator==(const PipelineSpec& a, const PipelineSpec& b) {
    return std::memcmp(&a, &b, sizeof(PipelineSpec)) == 0;
}

//@own: D10: FNV-1a over the Spec's 16 bytes
std::size_t PipelineSpecHash::operator()(const PipelineSpec& spec) const {
    unsigned char bytes[sizeof(PipelineSpec)];
    std::memcpy(bytes, &spec, sizeof bytes);
    std::uint64_t h = 0xCBF29CE484222325ull;
    for (unsigned char byte : bytes) {
        h ^= byte;
        h *= 0x100000001B3ull;
    }
    return static_cast<std::size_t>(h);
}

//@re D QuartzCore __ZNK2CA3OGL12MetalContext17get_pipeline_specENS0_5Metal12VertexLayoutE
std::uint8_t KeyBlendFunction(std::uint8_t blend, bool blended, std::uint16_t functionFlags) {
    // 0x18df5743c..0x18df57464: +496 of 0 stays 0; a texture function whose flags have bit 3 keeps the state's; 1 becomes 63
    // (CMP W15, #1 / CSEL), and so does any other blend without +497 bit 0 (TST W16, #1 / CSEL).
    if (blend == 0) return 0;
    if ((functionFlags & 8) != 0) return blend;
    if (blend == 1 || !blended) return 63;
    return blend;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext8Pipeline4Spec19lift_blend_functionEv
LiftedBlend LiftBlendFunction(std::uint8_t function, std::uint16_t functionFlags, PixelFormat target, bool borrowedIndex,
                              bool hdrScale, std::uint8_t uberBits) {
    const LiftedBlend kept {function, 63};
    // TBNZ W9, #3 at 0x18dd4a0c0: a texture function whose flags have bit 3 keeps its blend in the fragment.
    if ((functionFlags & 8) != 0) return kept;
    // Row 1: 3 and 63 are lifted.
    if (function == 3 || function == 63) return {63, function};
    // F: the target is 115 or 125 (125 is no stage 1 format).
    const bool f = target == PixelFormat::Rgba16Float;
    std::uint8_t b = function;
    // Row 2: 61 with none of H, A, F becomes 12 (+14 &= 0x78FFCCFF) and goes on.
    if (b == 61 && !hdrScale && !borrowedIndex && !f) b = 12;
    const std::uint8_t flags = BlendFunctionFlags(b);
    const LiftedBlend stays {b, 63};
    if ((borrowedIndex || f) && (flags & 0x20) != 0) return stays;       // row 3
    if (b > 25) return stays;                                             // row 4
    if (b == 12 && (borrowedIndex || f || hdrScale)) return stays;        // row 5
    if (hdrScale && (flags & 0x10) != 0) return stays;                    // row 6
    if (b == 0) return stays;                                             // row 7
    if ((uberBits & 7) != 0 && (flags & 1) != 0) return stays;            // row 8
    return {63, b};                                                       // row 9
}

//@re D QuartzCore __ZNK2CA3OGL12MetalContext17get_pipeline_specENS0_5Metal12VertexLayoutE
PipelineSpec PipelineSpecOf(KernelId kernel, PixelFormat target, std::uint8_t blend, bool blended, std::uint8_t attachments) {
    const Kernel& record = KernelRegistry::Of(kernel);
    PipelineSpec spec;
    spec.kernel = kernel;
    spec.targetFormat = static_cast<std::uint16_t>(target);
    // lift_blend_function at the end of get_pipeline_spec (0x18df57650, 0x18df57960), over the key's blend at +14 bits 8..13.
    // A stage 1 draw renders to attachment 0 (a borrowed attachment is the second, read), so the index is 0; no HDR scale
    // and no uber bits at +14 bits 16..18.
    const LiftedBlend lifted = LiftBlendFunction(KeyBlendFunction(blend, blended, record.functionFlags), record.functionFlags,
                                                 target, false, false, 0);
    spec.blendFunction = lifted.pipeline;
    spec.fragmentBlend = lifted.fragment;
    // The glass background's variants: the E = 1, R = 2, C = 4 bits of texture functions 70..77 and 78..85.
    const std::uint8_t tf = record.textureFunction;
    if (tf >= 70 && tf <= 77) spec.variant = static_cast<std::uint8_t>((tf - 70) & 7);
    if (tf >= 78 && tf <= 85) spec.variant = static_cast<std::uint8_t>((tf - 78) & 7);
    spec.attachments = attachments;
    return spec;
}

} // namespace Glassier::Render
