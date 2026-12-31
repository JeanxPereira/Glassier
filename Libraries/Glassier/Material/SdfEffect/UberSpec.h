#pragma once

// The fragment program of an uber draw, as QuartzCore 26B131 describes it: CA::OGL::MetalContext::FragmentShader::Spec
// (the bytes the pipeline cache keys on), the FragmentShaderConfig get_config reads out of it, and the function constants
// create_function_constants specializes fixed_frag_lph_cph with.
//
// Spec bytes read (get_config 0x18dd4ac64, create_function_constants 0x18df5888c): per image i (0, 1) the 16-bit word at
// 7i (image function bits 0..5, coordinate function 6..8, filter 9..12, has-image bit 15, the memoryless attachment as
// the signed bits 13..15), the byte at 7i + 2 (colour inputs bits 0..2, first colour opcode bits 3..7) and the dword at
// 7i + 3 (five more opcodes of five bits, opaque bit 25); the dword at 14 (texture function bits 0..7, blend 8..13,
// destination function 16..18, vertex layout 19..20, attachment count 21..22, dest index 24..25, generic bit 26, noise
// bits 26..27, perspective bit 29, framebuffer fetch bit 30, extended range bit 31); byte 17 bit 2 (the config is not
// specialized); byte 18 (unbounded bit 0, premultiply 1, EDR factor 2, HDR scale 3, clamp 5, debug XR 6).

#include <array>
#include <cstdint>
#include <map>

namespace Glassier::Material::SdfEffect {

struct UberSpec {
    std::array<std::uint8_t, 20> bytes{};

    std::uint16_t ImageWord(unsigned image) const;
    std::uint32_t Dword(unsigned offset) const;
};

// CA::OGL::Metal::FragmentShaderConfig as get_config writes it: 52 bytes, the two images (16 bytes each: function,
// coordinate function, filter, -, four colour opcodes, two extended opcodes, colour inputs, opaque, plane count, texcoord
// count, memoryless index, -) then vertex layout, texture function, blend, destination function, image count, dest index,
// dest count, noise width, the byte of 0x18e1196a4, clamp, extended range, unbounded, debug XR, premultiply, HDR scale,
// EDR factor, and zeros.
using FragmentShaderConfig = std::array<std::uint8_t, 52>;

// CA::OGL::MetalContext::FragmentShader::Spec::get_config. Throws std::logic_error for a texture function whose
// texture_function_info entry Glassier has not read (it holds 67 and 68).
FragmentShaderConfig GetConfig(const UberSpec& spec);

// CA::OGL::MetalContext::FragmentShader::Spec::create_function_constants: the sixty function constants, by their Metal
// id (fc_texture_function is 28), each as setConstantValue gives it: a bool or uchar its byte, a uchar4 or uchar2 its
// bytes with byte 0 lowest. Throws std::logic_error where get_config does, and for the unspecialized config (byte 17
// bit 2), whose branch is unread.
std::map<std::uint32_t, std::uint32_t> CreateFunctionConstants(const UberSpec& spec);

// The spec of the draw TestKernelParity judges: texture function `textureFunction` (67 or 68) over one sampled image
// (image function 0, coordinate function 0, filter 0, has-image, no memoryless attachment), blend 63, everything else
// zero. An SDF layer's highlight draws with this spec when its field is a surface (SDFNode::apply's source surface).
UberSpec SampledSdfEffectSpec(std::uint8_t textureFunction);

// The spec of an SDF effect drawn over the analytic field of the layer's inlined element (SDFNode::apply with no source
// surface: emit_sdf_bounds with a vertex grid, CA::OGL::Layer+200 the element): image 0's function is the one
// emit_sdf_bounds_internal stores at ContextState+0x11 (20 the nine-part form's edges, 21 equal corners, 22 differing
// ones), and get_pipeline_spec (0x18df57398) makes the image word that function | 0xE000 without looking up a texture
// (20..22 are inside its mask 0x42000FFFE00). Blend 63 as the sampled spec, everything else zero. Throws
// std::invalid_argument for another image function.
UberSpec AnalyticSdfEffectSpec(std::uint8_t textureFunction, std::uint8_t imageFunction);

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
