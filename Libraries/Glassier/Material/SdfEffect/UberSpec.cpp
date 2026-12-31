#include "Material/SdfEffect/UberSpec.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string>

namespace Glassier::Material::SdfEffect {

namespace {

// CA::OGL::tex_image_count (0x18e1105d0): the images of each texture function.
constexpr std::uint8_t kTexImageCount[136] = {
    0, 1, 1, 1, 1, 2, 2, 2, 1, 1, 2, 1, 1, 0, 2, 2, 1, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 1, 1, 2, 1, 2, 2, 1, 1, 1, 1, 1, 0, 1, 2, 1, 1, 1, 2, 1, 1, 1, 1, 1, 2, 1, 2, 1, 1, 1,
    1, 1, 2, 2, 2, 2, 2, 2, 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 2, 1, 1, 1, 2, 1, 1, 1, 2, 2, 2, 2, 2, 1, 1, 1,
    1, 1, 1, 1, 1, 0, 0, 0, 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, 1, 1, 1, 0};

// CA::OGL::MetalContext::image_function_info (0x18e1060ec): two bytes per image function, the first its flags
// (2: a YCbCr image, 8: reads the destination).
constexpr std::uint8_t kImageFunctionInfo[96] = {
    0, 0,  0, 0,  0, 0,  0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x10, 0, 0x10, 0, 0x10, 0, 0x40, 0, 0x20, 0, 0x30, 0, 0,
    0, 0x10, 0, 0, 0, 0, 2, 0, 3, 0, 3, 0, 0, 0, 0, 0, 0, 6, 0, 0, 0, 1, 0, 1, 0, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, 6, 0, 8, 0, 2, 0, 6, 0, 0, 0, 0, 1, 0, 1};

// CA::OGL::MetalContext::texture_filter_info (0x18e10614c): per filter, bit 1 the ASG 7x7 weights.
constexpr std::uint8_t kTextureFilterInfo[12] = {0, 0, 0, 0, 1, 1, 1, 1, 1, 3, 0, 0};

// CA::OGL::image_plane_count (0x18e110658).
constexpr std::uint8_t kImagePlaneCount[80] = {
    1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1,
    3, 3, 0, 1, 2, 3, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 1, 3};

// The texcoord count of each image function (0x18e119c20, no symbol; get_config reads it).
constexpr std::uint8_t kTexcoordCount[64] = {
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 2, 1, 1, 1, 1, 1,
    1, 1, 1, 1, 1, 0, 1, 1, 1, 2, 0, 1, 2, 2, 1, 1, 0x40, 0x40, 0, 0x80, 0xc0, 0x4e, 0x80, 0x40, 0x80, 0, 0, 0x80, 0x80, 0, 0x80, 0x80};

// The byte of each texture function at 0x18e1196a4 (no symbol; get_config's byte 40).
constexpr std::uint8_t kConfigByte40[136] = {1, 0, 0, 1, 1, 1, 1, 1, 1, 1, 0, 1, 1, 1, 1, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                             0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                             0, 1};  // the rest are zero

// The flags (the u16 at +6) of CA::OGL::MetalContext::texture_function_info (0x18e105be4, 8 bytes an entry) for the
// texture functions Glassier has read: 67 (00 a4 8c 8c 00 00 00 00) and 68 (00 ac 8c 8c 00 00 00 00).
//@own: the two texture_function_info entries read, refusing the others
std::uint16_t TextureFunctionFlags(unsigned textureFunction)
{
    if (textureFunction == 67 || textureFunction == 68) return 0;
    throw std::logic_error("texture_function_info entry " + std::to_string(textureFunction) + " is not read");
}

// The Metal ids of fixed_frag_lph_cph's function constants (`MTL_FC_INIT_<id>` of QuartzCore.default_mod237, 26B131).
constexpr std::uint32_t kGeneric = 0, kVertexLayout = 3, kFramebufferFetch = 4, kAttachmentCount = 5, kHasLodBias = 7,
                        kHasNoiseScale = 8, kHasYcbcrMatrix = 9, kHasGammaLuts = 10, kHasAsgWeights = 11,
                        kHasAttachment0 = 12, kHasImage0A = 15, kHasNoiseTex = 21, kHasLutTex = 22, kHasColorParams = 23,
                        kHasColorTrc0 = 24, kHasColorCube0 = 26, kTextureFunction = 28, kBlendFunction = 29,
                        kDestinationFunction = 31, kImageCount = 32, kDestIndex = 34, kDestCount = 35, kNoiseWidth = 36,
                        kClampColor = 37, kExtendedRange = 38, kUnboundedRange = 39, kDebugXr = 40, kHasPremultiply = 41,
                        kHasHdrScale = 42, kHasEdrFactor = 43, kPerspective = 46, kImageFunction0 = 47,
                        kCoordFunction0 = 49, kPlaneCount0 = 51, kTexcoordCount0 = 53, kMemorylessIndex0 = 55,
                        kColorInputs0 = 57, kColorOpcodes0 = 59, kColorOpcodesExt0 = 61, kColorOpaque0 = 63, kFilter0 = 65;

// The six colour opcodes of an image: byte 7i + 2 >> 3, then five 5-bit fields of the dword at 7i + 3.
//@re D QuartzCore __ZNK2CA3OGL12MetalContext14FragmentShader4Spec25create_function_constantsERN1X11DebugStreamE
std::array<std::uint8_t, 6> ColorOpcodes(const UberSpec& spec, unsigned image)
{
    const std::uint32_t d = spec.Dword(7 * image + 3);
    return {std::uint8_t(spec.bytes[7 * image + 2] >> 3), std::uint8_t(d & 0x1F),         std::uint8_t((d >> 5) & 0x1F),
            std::uint8_t((d >> 10) & 0x1F),               std::uint8_t((d >> 15) & 0x1F), std::uint8_t((d >> 20) & 0x1F)};
}

}  // namespace

//@own: the little-endian halfword of the spec's bytes the binary loads with LDRH
std::uint16_t UberSpec::ImageWord(unsigned image) const
{
    return std::uint16_t(bytes[7 * image] | bytes[7 * image + 1] << 8);
}

//@own: the little-endian word of the spec's bytes the binary loads with LDUR
std::uint32_t UberSpec::Dword(unsigned offset) const
{
    std::uint32_t v;
    std::memcpy(&v, bytes.data() + offset, 4);
    return v;
}

//@re D QuartzCore __ZNK2CA3OGL12MetalContext14FragmentShader4Spec10get_configEv
FragmentShaderConfig GetConfig(const UberSpec& spec)
{
    FragmentShaderConfig c{};
    c[14] = 0xFF;
    c[30] = 0xFF;
    const std::uint32_t d = spec.Dword(14);
    const unsigned tf = d & 0xFF;
    const std::uint16_t flags = TextureFunctionFlags(tf);
    c[32] = std::uint8_t((d >> 19) & 3);
    c[33] = std::uint8_t(tf);
    c[34] = std::uint8_t((d >> 8) & 0x3F);
    c[35] = std::uint8_t((d >> 16) & 7);
    const unsigned images = kTexImageCount[tf];
    c[36] = std::uint8_t(images);
    c[37] = std::uint8_t((d >> 24) & 3);
    bool reads = true;
    if ((~d & 0x3F00) == 0 && (flags & 2) == 0) {
        reads = false;
        for (unsigned i = 0; i < images; ++i)
            if (kImageFunctionInfo[2 * (spec.ImageWord(i) & 0x3F)] & 8) reads = true;
    }
    c[38] = reads;
    c[39] = std::uint8_t((d >> 22) & 0x20);
    c[40] = tf < sizeof kConfigByte40 ? kConfigByte40[tf] : 0;
    const unsigned b18 = spec.bytes[18];
    c[41] = (b18 >> 5) & 1;
    c[42] = std::uint8_t(d >> 31);
    c[43] = b18 & 1;
    c[44] = (b18 >> 6) & 1;  // qword_18E1173B8: the shifts -6, -1, -3, -2 of byte 18
    c[45] = (b18 >> 1) & 1;
    c[46] = (b18 >> 3) & 1;
    c[47] = (b18 >> 2) & 1;
    for (unsigned i = 0; i < images; ++i) {
        std::uint8_t* image = c.data() + 16 * i;
        const std::uint16_t word = spec.ImageWord(i);
        const std::array<std::uint8_t, 6> op = ColorOpcodes(spec, i);
        image[0] = word & 0x3F;
        image[1] = (word >> 6) & 7;
        image[2] = (word >> 9) & 0xF;
        std::copy(op.begin(), op.end(), image + 4);
        image[10] = spec.bytes[7 * i + 2] & 7;
        image[11] = (spec.Dword(7 * i + 3) >> 25) & 1;
        image[12] = kImagePlaneCount[word & 0x3F];
        image[13] = kTexcoordCount[word & 0x3F];
        image[14] = std::uint8_t(std::int16_t(word) >> 13);
    }
    return c;
}

//@re D QuartzCore __ZNK2CA3OGL12MetalContext14FragmentShader4Spec25create_function_constantsERN1X11DebugStreamE
std::map<std::uint32_t, std::uint32_t> CreateFunctionConstants(const UberSpec& spec)
{
    if (spec.bytes[17] & 4) throw std::logic_error("create_function_constants of an unspecialized config is not read");
    const FragmentShaderConfig config = GetConfig(spec);
    const std::uint32_t d = spec.Dword(14);
    const unsigned tf = d & 0xFF;
    const std::uint16_t flags = TextureFunctionFlags(tf);
    const unsigned images = kTexImageCount[tf];
    const bool generic = (d & 0x4000000) != 0;
    std::map<std::uint32_t, std::uint32_t> fc;
    fc[kGeneric] = generic;
    fc[kVertexLayout] = (d >> 19) & 3;
    fc[kFramebufferFetch] = (d & 0x40000000) != 0;
    fc[kAttachmentCount] = (d >> 21) & 3;
    bool lodBias = generic;
    if (!generic && (flags & 0x20) == 0)
        for (unsigned i = 0; i < images; ++i)
            if (((1ull << (spec.ImageWord(i) & 63)) & 0x42000FFFE00ull) == 0) lodBias = true;
    fc[kHasLodBias] = lodBias;
    fc[kHasNoiseScale] = (d & 0xC000000) != 0;
    bool ycbcr = generic, asg = generic, colorParams = generic;
    for (unsigned i = 0; i < images && !generic; ++i) {
        const std::uint16_t word = spec.ImageWord(i);
        if (kImageFunctionInfo[2 * (word & 0x3F)] & 2) ycbcr = true;
        if (kTextureFilterInfo[(word >> 9) & 0xF] & 2) asg = true;
        if (spec.bytes[7 * i + 2] > 7 || (spec.Dword(7 * i + 3) & 0x1FFFFFF) != 0) colorParams = true;
    }
    fc[kHasYcbcrMatrix] = ycbcr;
    fc[kHasGammaLuts] = generic || (spec.bytes[18] & 4) != 0 || (flags & 0x80) != 0;
    fc[kHasAsgWeights] = asg;
    fc[kHasNoiseTex] = (d & 0xC000000) != 0;
    fc[kHasColorParams] = colorParams;
    fc[kHasLutTex] = generic || (flags & 0x200) != 0;
    for (std::uint32_t a = 0; a < 3; ++a) fc[kHasAttachment0 + a] = 0;
    fc[kTextureFunction] = config[33];
    fc[kBlendFunction] = config[34];
    fc[kDestinationFunction] = config[35];
    fc[kImageCount] = config[36];
    fc[kDestIndex] = config[37];
    fc[kDestCount] = config[38];
    fc[kNoiseWidth] = config[39];
    fc[kClampColor] = config[41];
    fc[kExtendedRange] = config[42];
    fc[kUnboundedRange] = config[43];
    fc[kDebugXr] = config[44];
    fc[kHasPremultiply] = config[45];
    fc[kHasHdrScale] = config[46];
    fc[kHasEdrFactor] = config[47];
    fc[kPerspective] = (d & 0x20000000) != 0;
    for (unsigned i = 0; i < 2; ++i) {
        const std::uint8_t* image = config.data() + 16 * i;
        fc[kImageFunction0 + i] = image[0];
        fc[kCoordFunction0 + i] = image[1];
        fc[kPlaneCount0 + i] = image[12];
        fc[kTexcoordCount0 + i] = image[13];
        fc[kMemorylessIndex0 + i] = std::uint8_t(image[14] + 1);
        fc[kFilter0 + i] = image[2];
        fc[kColorInputs0 + i] = image[10];
        fc[kColorOpcodes0 + i] = image[4] | image[5] << 8 | image[6] << 16 | std::uint32_t(image[7]) << 24;
        fc[kColorOpcodesExt0 + i] = image[8] | image[9] << 8;
        fc[kColorOpaque0 + i] = image[11] != 0;
        const std::array<std::uint8_t, 6> op = ColorOpcodes(spec, i);
        fc[kHasColorTrc0 + i] = std::any_of(op.begin(), op.end(), [](std::uint8_t o) { return o == 7; });
        fc[kHasColorCube0 + i] = std::any_of(op.begin(), op.end(), [](std::uint8_t o) {
            const unsigned v = unsigned(o) - 8;
            return v < 0xF && ((0x4807u >> v) & 1) != 0;
        });
        const std::uint16_t word = spec.ImageWord(i);
        for (unsigned plane = 0; plane < 3; ++plane) {
            bool has = true;
            if (!generic) {
                const unsigned count = tf == 61 ? 2u : kTexImageCount[tf];
                if (i >= count || plane >= kImagePlaneCount[word & 0x3F] || (i < kTexImageCount[tf] && (word & 0x8000) == 0))
                    has = false;
            }
            fc[kHasImage0A + 2 * plane + i] = has;
        }
    }
    return fc;
}

//@own: the configuration of the judged uber cases (KernelCases.py sdf_effect_constants), not a draw Apple was seen to make
UberSpec SampledSdfEffectSpec(std::uint8_t textureFunction)
{
    UberSpec spec;
    spec.bytes[1] = 0xE0;
    spec.bytes[14] = textureFunction;
    spec.bytes[15] = 63;
    return spec;
}

//@re D QuartzCore __ZNK2CA3OGL12MetalContext17get_pipeline_specENS0_5Metal12VertexLayoutE
UberSpec AnalyticSdfEffectSpec(std::uint8_t textureFunction, std::uint8_t imageFunction)
{
    if (imageFunction < 20 || imageFunction > 22)
        throw std::invalid_argument("image function " + std::to_string(imageFunction) + " is not an analytic SDF field");
    UberSpec spec;
    const std::uint16_t word = std::uint16_t(imageFunction | 0xE000);  // v49 = v48 | 0xE000: inside the mask 0x42000FFFE00
    spec.bytes[0] = std::uint8_t(word & 0xFF);
    spec.bytes[1] = std::uint8_t(word >> 8);
    spec.bytes[14] = textureFunction;
    spec.bytes[15] = 63;
    return spec;
}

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
