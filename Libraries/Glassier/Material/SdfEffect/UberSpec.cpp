#include "Material/SdfEffect/UberSpec.h"

#include <stdexcept>
#include <string>

namespace Glassier::Material::SdfEffect {

// get_pipeline_spec (0x18df5743c..70): v16 = +496; when it is not 0 and the function's flags lack 8, 1 becomes 63 and so
// does any blend without +497 bit 0; the spec takes it at bits 8..13. lift_blend_function (0x18dd4a090) sends 3 and 63
// to LABEL_4: without flags bit 3, the pipeline's +23 bits 18..23 take the blend and the fragment's become 0x3F.
//@re D QuartzCore __ZNK2CA3OGL12MetalContext17get_pipeline_specENS0_5Metal12VertexLayoutE
UberBlend UberBlendOf(std::uint8_t blend, bool blendingEnabled, std::uint16_t textureFunctionFlags)
{
    if ((textureFunctionFlags & 8) != 0)
        throw std::logic_error("UberBlendOf: a texture function whose flags keep the blend is not read");
    std::uint8_t b = blend;
    if (b != 0 && (b == 1 || !blendingEnabled)) b = 63;
    UberBlend result;
    if (b > 0x19 && b != 61 && b != 63) {
        // lift_blend_function: v8 > 0x19 returns at LABEL_22 (61 alone is rewritten before it); the pipeline keeps
        // get_pipeline_spec's 0xFC0000.
        result.fragment = b;
        result.pipeline = 63;
        return result;
    }
    // 8 (destIn): LABEL_4 on every path (blend_function_info[8]'s word is 0).
    if (b != 3 && b != 63 && b != 8)
        throw std::logic_error("UberBlendOf: lift_blend_function's path for blend " + std::to_string(b) + " is not read");
    result.pipeline = b;
    result.fragment = 63;
    return result;
}

}  // namespace Glassier::Material::SdfEffect
