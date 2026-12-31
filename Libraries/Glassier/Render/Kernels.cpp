#include <stdexcept>
#include <string>
#include <Glassier/Render/Kernel.h>

#include <GlassierKernels.h>

#include <cstring>
#include <mutex>

namespace Glassier::Render {

namespace {

using enum BindingResource;
constexpr BindingKind kBuffer = BindingKind::StorageBuffer;
constexpr BindingKind kCombined = BindingKind::CombinedImageSampler;
constexpr BindingKind kSampled = BindingKind::SampledImage;
constexpr BindingKind kSamplerKind = BindingKind::Sampler;
constexpr BindingKind kInput = BindingKind::InputAttachment;

// The arguments each kernel pair declares (Material/Kernels): UberCopy.vert and UberCopy.frag; DownsampleBlur.vert and
// VariableBlurDownsample.glsl (39 and 40 alike); SdfFilter.vert with GlassBackgroundSdf.glsl and GlassForegroundSdf.glsl;
// UberCopy.vert with UberSdfEffectBlended.frag (67 and 68 alike) and with UberSdfElement.frag (1 over an analytic field);
// VariableBlur.vert with GlassBackground.glsl and GlassForeground.glsl.
constexpr KernelBinding kCopyBindings[] = {
    {2, kBuffer, true, MvpMatrix},  {3, kBuffer, true, TextureMatrix},  {33, kBuffer, false, Uniforms},
    {34, kBuffer, false, LodBias},  {67, kSampled, false, SeparateTexture}, {192, kSamplerKind, false, Sampler},
};
constexpr KernelBinding kSdfEffectBindings[] = {
    {2, kBuffer, true, MvpMatrix}, {3, kBuffer, true, TextureMatrix}, {33, kBuffer, false, Uniforms},
    {1, kInput, false, Destination},
};
// The SDF effects over a field surface (image function 0): the surface bind_filter_surface bound at unit 0, sampled.
constexpr KernelBinding kSdfEffectFieldBindings[] = {
    {2, kBuffer, true, MvpMatrix},  {3, kBuffer, true, TextureMatrix},      {33, kBuffer, false, Uniforms},
    {34, kBuffer, false, LodBias},  {67, kSampled, false, SeparateTexture}, {192, kSamplerKind, false, Sampler},
    {1, kInput, false, Destination},
};
// The tint group's fill (texture function 60): UberSdfFill.frag over an analytic field, UberSdfFillField.frag over a field
// surface bound at unit 0; destIn is the pipeline's, so neither reads the destination.
constexpr KernelBinding kSdfFillBindings[] = {
    {2, kBuffer, true, MvpMatrix},
    {3, kBuffer, true, TextureMatrix},
    {33, kBuffer, false, Uniforms},
};
constexpr KernelBinding kSdfFillFieldBindings[] = {
    {2, kBuffer, true, MvpMatrix},  {3, kBuffer, true, TextureMatrix},      {33, kBuffer, false, Uniforms},
    {34, kBuffer, false, LodBias},  {67, kSampled, false, SeparateTexture}, {192, kSamplerKind, false, Sampler},
};
// The tint group's gradient (texture function 61) through blend 42: the colour map at texture(4), the destination and the
// backdrop as input attachments 0 and 1.
constexpr KernelBinding kSdfGradientBindings[] = {
    {2, kBuffer, true, MvpMatrix},     {3, kBuffer, true, TextureMatrix}, {33, kBuffer, false, Uniforms},
    {68, kCombined, false, ColorMap},  {1, kInput, false, Destination},  {4, kInput, false, Backdrop},
};
constexpr KernelBinding kSdfGradientFieldBindings[] = {
    {2, kBuffer, true, MvpMatrix},    {3, kBuffer, true, TextureMatrix},      {33, kBuffer, false, Uniforms},
    {34, kBuffer, false, LodBias},    {67, kSampled, false, SeparateTexture}, {192, kSamplerKind, false, Sampler},
    {68, kCombined, false, ColorMap}, {1, kInput, false, Destination},       {4, kInput, false, Backdrop},
};
// Through blend 43, which reads the destination alone.
constexpr KernelBinding kSdfGradientVibrantBindings[] = {
    {2, kBuffer, true, MvpMatrix},    {3, kBuffer, true, TextureMatrix}, {33, kBuffer, false, Uniforms},
    {68, kCombined, false, ColorMap}, {1, kInput, false, Destination},
};
constexpr KernelBinding kSdfGradientVibrantFieldBindings[] = {
    {2, kBuffer, true, MvpMatrix},    {3, kBuffer, true, TextureMatrix},      {33, kBuffer, false, Uniforms},
    {34, kBuffer, false, LodBias},    {67, kSampled, false, SeparateTexture}, {192, kSamplerKind, false, Sampler},
    {68, kCombined, false, ColorMap}, {1, kInput, false, Destination},
};
constexpr KernelBinding kDownsampleBindings[] = {
    {2, kBuffer, true, MvpMatrix},
    {3, kBuffer, true, TextureMatrix},
    {33, kBuffer, false, Uniforms},
    {67, kCombined, false, Texture},
};
// The Gaussian blur's kernels (Downsample4, NarrowBlur, SinglePassBlur3) with DownsampleBlur.vert: texture0 without a
// sampler, sampler0, u, edr_scale.
constexpr KernelBinding kGaussianBlurBindings[] = {
    {2, kBuffer, true, MvpMatrix},  {3, kBuffer, true, TextureMatrix},      {33, kBuffer, false, Uniforms},
    {38, kBuffer, false, EdrScale}, {67, kSampled, false, SeparateTexture}, {192, kSamplerKind, false, Sampler},
};
constexpr KernelBinding kBackgroundSdfBindings[] = {
    {2, kBuffer, true, MvpMatrix},    {33, kBuffer, false, Uniforms},  {38, kBuffer, false, EdrScale},
    {41, kBuffer, false, DataBuffer}, {67, kCombined, false, Texture},
};
constexpr KernelBinding kBackgroundBindings[] = {
    {2, kBuffer, true, MvpMatrix},  {3, kBuffer, true, TextureMatrices}, {33, kBuffer, false, Uniforms},
    {38, kBuffer, false, EdrScale}, {41, kBuffer, false, DataBuffer},    {67, kCombined, false, Texture},
    {68, kCombined, false, FieldTexture},
};
constexpr KernelBinding kForegroundBindings[] = {
    {2, kBuffer, true, MvpMatrix},  {3, kBuffer, true, TextureMatrices}, {33, kBuffer, false, Uniforms},
    {38, kBuffer, false, EdrScale}, {67, kCombined, false, Texture},     {68, kCombined, false, FieldTexture},
};
constexpr KernelBinding kForegroundSdfBindings[] = {
    {2, kBuffer, true, MvpMatrix},
    {33, kBuffer, false, Uniforms},
    {38, kBuffer, false, EdrScale},
    {67, kCombined, false, Texture},
};
// The layer graph's uber function (UberFixed.vert with UberFixed.frag or UberFixedDest.frag): both units' textures and
// samplers, their texture matrices, the uniforms and the lod bias; the destination as input attachment 0 for the second.
constexpr KernelBinding kUberFixedBindings[] = {
    {2, kBuffer, true, MvpMatrix},          {3, kBuffer, true, TextureMatrices},      {33, kBuffer, false, Uniforms},
    {34, kBuffer, false, LodBias},          {67, kSampled, false, SeparateTexture},   {192, kSamplerKind, false, Sampler},
    {68, kSampled, false, SeparateTexture1}, {193, kSamplerKind, false, Sampler1},
};
constexpr KernelBinding kUberFixedDestBindings[] = {
    {2, kBuffer, true, MvpMatrix},          {3, kBuffer, true, TextureMatrices},      {33, kBuffer, false, Uniforms},
    {34, kBuffer, false, LodBias},          {67, kSampled, false, SeparateTexture},   {192, kSamplerKind, false, Sampler},
    {68, kSampled, false, SeparateTexture1}, {193, kSamplerKind, false, Sampler1},    {1, kInput, false, Destination},
};
// Blend 42 on the layer graph's uber function: the destination as input attachment 0 and the backdrop as input attachment 1.
constexpr KernelBinding kUberFixedBackdropBindings[] = {
    {2, kBuffer, true, MvpMatrix},          {3, kBuffer, true, TextureMatrices},      {33, kBuffer, false, Uniforms},
    {34, kBuffer, false, LodBias},          {67, kSampled, false, SeparateTexture},   {192, kSamplerKind, false, Sampler},
    {68, kSampled, false, SeparateTexture1}, {193, kSamplerKind, false, Sampler1},    {1, kInput, false, Destination},
    {4, kInput, false, Backdrop},
};

// The compute kernels' storage buffers, in the order Dispatch binds them (the set layouts the drivers and GpuLinearHalves
// made: every binding from 0 to the last).
constexpr KernelBinding kStorage1[] = {{0, kBuffer, false, Storage}};
constexpr KernelBinding kStorage2[] = {{0, kBuffer, false, Storage}, {1, kBuffer, false, Storage}};
constexpr KernelBinding kStorage3[] = {{0, kBuffer, false, Storage}, {1, kBuffer, false, Storage}, {2, kBuffer, false, Storage}};
constexpr KernelBinding kStorage4[] = {{0, kBuffer, false, Storage}, {1, kBuffer, false, Storage}, {2, kBuffer, false, Storage}, {3, kBuffer, false, Storage}};
constexpr KernelBinding kStorage6[] = {{0, kBuffer, false, Storage}, {1, kBuffer, false, Storage}, {2, kBuffer, false, Storage},
                                       {3, kBuffer, false, Storage}, {4, kBuffer, false, Storage}, {5, kBuffer, false, Storage}};

// texture_function_info's 8-byte entries (MetalContext::texture_function_info, 0x18e105be4 on 26B131): byte 0 the fragment
// shader type, bytes 1..5 the argument descriptors, bytes 6..7 the flags word. FragmentShaderTable.md has the
// table; 60 and 61 are `re bytes QuartzCore 0x18e105dc4 16`, 62 to 65 `re bytes QuartzCore 0x18e105dd4 32`.
struct FunctionInfo {
    std::uint8_t textureFunction;
    std::uint8_t bytes[8];
};
constexpr FunctionInfo kFunctionInfo[] = {
    {1, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}},  {27, {0x01, 0x42, 0x94, 0x00, 0x00, 0x00, 0x60, 0x00}},
    {28, {0x02, 0x42, 0x94, 0x00, 0x00, 0x00, 0x60, 0x00}},
    // 30's entry has no argument: its vertex function reads the direction from Context+176, here one float2 for the fragment.
    {30, {0x04, 0x0A, 0x00, 0x00, 0x00, 0x00, 0x60, 0x00}},
    {29, {0x03, 0x42, 0x94, 0x00, 0x00, 0x00, 0x60, 0x00}},
    {33, {0x07, 0x42, 0x94, 0x89, 0x00, 0x00, 0x60, 0x00}}, {34, {0x08, 0x42, 0x94, 0x89, 0x00, 0x00, 0x60, 0x00}},
    {35, {0x09, 0x42, 0x94, 0x89, 0x00, 0x00, 0x60, 0x00}}, {36, {0x0A, 0x42, 0x94, 0x89, 0x00, 0x00, 0x60, 0x00}},
    {37, {0x0B, 0x42, 0x94, 0x89, 0x00, 0x00, 0x60, 0x00}}, {38, {0x0C, 0x42, 0x94, 0x89, 0x00, 0x00, 0x60, 0x00}},
    {45, {0x0D, 0x42, 0x94, 0x89, 0x00, 0x00, 0x60, 0x00}}, {60, {0x00, 0x8C, 0x8C, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {61, {0x00, 0x0C, 0x8C, 0x00, 0x00, 0x00, 0x00, 0x00}}, {62, {0x00, 0x9C, 0x8C, 0x8C, 0x00, 0x00, 0x00, 0x00}},
    {63, {0x00, 0x8C, 0x8C, 0x00, 0x00, 0x00, 0x00, 0x00}}, {64, {0x00, 0x8C, 0x8C, 0x00, 0x00, 0x00, 0x00, 0x00}},
    {65, {0x00, 0x8C, 0x8C, 0x8C, 0x00, 0x00, 0x00, 0x00}}, {67, {0x00, 0xA4, 0x8C, 0x8C, 0x00, 0x00, 0x00, 0x00}},
    {68, {0x00, 0xAC, 0x8C, 0x8C, 0x00, 0x00, 0x00, 0x00}}, {39, {0x0E, 0x0C, 0x0C, 0x00, 0x00, 0x00, 0x60, 0x00}},
    {40, {0x0F, 0x0C, 0x0C, 0x00, 0x00, 0x00, 0x60, 0x00}}, {41, {0x10, 0x0C, 0x0C, 0x0C, 0x0C, 0x00, 0x60, 0x00}},
    {70, {0x1A, 0x2C, 0x2C, 0xAC, 0xAC, 0x00, 0x40, 0x01}},
    {71, {0x1B, 0x2C, 0x2C, 0xAC, 0xAC, 0x00, 0x40, 0x01}}, {72, {0x1C, 0x2C, 0x2C, 0xAC, 0xAC, 0x00, 0x40, 0x01}},
    {73, {0x1D, 0x2C, 0x2C, 0xAC, 0xAC, 0x00, 0x40, 0x01}}, {74, {0x1E, 0x2C, 0x2C, 0xAC, 0xAC, 0x00, 0x40, 0x01}},
    {75, {0x1F, 0x2C, 0x2C, 0xAC, 0xAC, 0x00, 0x40, 0x01}}, {76, {0x20, 0x2C, 0x2C, 0xAC, 0xAC, 0x00, 0x40, 0x01}},
    {77, {0x21, 0x2C, 0x2C, 0xAC, 0xAC, 0x00, 0x40, 0x01}}, {78, {0x22, 0x1C, 0x2C, 0x2C, 0xAC, 0xAC, 0x40, 0x01}},
    {79, {0x23, 0x1C, 0x2C, 0x2C, 0xAC, 0xAC, 0x40, 0x01}}, {80, {0x24, 0x1C, 0x2C, 0x2C, 0xAC, 0xAC, 0x40, 0x01}},
    {81, {0x25, 0x1C, 0x2C, 0x2C, 0xAC, 0xAC, 0x40, 0x01}}, {82, {0x26, 0x1C, 0x2C, 0x2C, 0xAC, 0xAC, 0x40, 0x01}},
    {83, {0x27, 0x1C, 0x2C, 0x2C, 0xAC, 0xAC, 0x40, 0x01}}, {84, {0x28, 0x1C, 0x2C, 0x2C, 0xAC, 0xAC, 0x40, 0x01}},
    {85, {0x29, 0x1C, 0x2C, 0x2C, 0xAC, 0xAC, 0x40, 0x01}}, {86, {0x2A, 0x2C, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00}},
    {87, {0x2B, 0x1C, 0x2C, 0x00, 0x00, 0x00, 0x40, 0x00}},
};

//@own: a lookup in the excerpt of texture_function_info above
const FunctionInfo& InfoOf(std::uint8_t textureFunction) {
    for (const FunctionInfo& info : kFunctionInfo)
        if (info.textureFunction == textureFunction) return info;
    throw std::logic_error("texture_function_info: no entry read for texture function " + std::to_string(textureFunction));
}

//@own: a draw kernel's record from its modules, its bindings and its texture_function_info entry
Kernel DrawKernel(std::string_view name, std::uint8_t textureFunction, std::uint8_t imageFunction,
                  std::span<const std::uint32_t> vertex, std::span<const std::uint32_t> fragment,
                  std::span<const KernelBinding> bindings, SamplerKind sampler, KernelSpecialization specialization,
                  std::uint8_t vertexAttributes) {
    const FunctionInfo& info = InfoOf(textureFunction);
    Kernel kernel;
    kernel.name = name;
    kernel.textureFunction = textureFunction;
    kernel.imageFunction = imageFunction;
    kernel.vertex = vertex;
    kernel.fragment = fragment;
    kernel.bindings = bindings;
    kernel.sampler = sampler;
    kernel.shaderType = info.bytes[0];
    std::memcpy(kernel.arguments, info.bytes + 1, 5);
    kernel.functionFlags = static_cast<std::uint16_t>(info.bytes[6] | (info.bytes[7] << 8));
    kernel.specialization = specialization;
    kernel.vertexAttributes = vertexAttributes;
    return kernel;
}

//@own: a compute kernel's record (R10: Glassier's own kernels, keyed by name)
Kernel ComputeKernel(std::string_view name, std::span<const std::uint32_t> compute, std::span<const KernelBinding> bindings,
                     std::uint32_t constantBytes) {
    Kernel kernel;
    kernel.name = name;
    kernel.compute = compute;
    kernel.bindings = bindings;
    kernel.constantBytes = constantBytes;
    return kernel;
}

constexpr std::string_view kSdfElementNames[3] = {"sdf_element_20", "sdf_element_21", "sdf_element_22"};
constexpr std::string_view kSdfEffectNames[2][4] = {
    {"sdf_effect_67_field", "sdf_effect_67_20", "sdf_effect_67_21", "sdf_effect_67_22"},
    {"sdf_effect_68_field", "sdf_effect_68_20", "sdf_effect_68_21", "sdf_effect_68_22"}};
constexpr std::string_view kSdfGlassHighlightNames[4] = {"sdf_glass_highlight_field", "sdf_glass_highlight_20", "sdf_glass_highlight_21",
                                                         "sdf_glass_highlight_22"};
constexpr std::string_view kSdfFillNames[4] = {"sdf_fill_field", "sdf_fill_20", "sdf_fill_21", "sdf_fill_22"};
constexpr std::string_view kSdfContourNames[4] = {"sdf_contour_field", "sdf_contour_20", "sdf_contour_21", "sdf_contour_22"};
constexpr std::string_view kSdfGradientNames[4] = {"sdf_gradient_field", "sdf_gradient_20", "sdf_gradient_21",
                                                   "sdf_gradient_22"};
constexpr std::string_view kSdfGradientVibrantNames[4] = {"sdf_gradient_vibrant_field", "sdf_gradient_vibrant_20", "sdf_gradient_vibrant_21",
                                                          "sdf_gradient_vibrant_22"};
constexpr std::string_view kNarrowBlurNames[6] = {"narrow_blur_7",  "narrow_blur_11", "narrow_blur_15",
                                                  "narrow_blur_19", "narrow_blur_23", "narrow_blur_27"};
// FragmentShaderTable.md: the +70 and +78 rules over glass_background[_sdf]_{minimal,e,r,re,c,ce,cr,all}.
constexpr std::string_view kBackgroundNames[8] = {"glass_background_minimal", "glass_background_e",  "glass_background_r",
                                                  "glass_background_re",      "glass_background_c",  "glass_background_ce",
                                                  "glass_background_cr",      "glass_background_all"};
constexpr std::string_view kBackgroundSdfNames[8] = {
    "glass_background_sdf_minimal", "glass_background_sdf_e",  "glass_background_sdf_r",  "glass_background_sdf_re",
    "glass_background_sdf_c",       "glass_background_sdf_ce", "glass_background_sdf_cr", "glass_background_sdf_all"};

// The push constants of the compute kernels: StoreTexelsArguments (first, count, format) and LinearHalves'
// Arguments (first, count) and DestinationHalves' (origin, layer, windowAt, window, part, caps, count,
// width, cap, side, shadowed, borderAt, borderColor), WindowTexels' too.
constexpr std::uint32_t kStoreTexelsConstants = 12,
                        kLinearHalvesConstants = 8, kDestinationHalvesConstants = 104;

} // namespace

//@own: D18: an open registry in place of texture_function_info's fixed table, so a later port adds an entry
void RegisterKernels() {
    static std::once_flag once;
    std::call_once(once, [] {
        using S = SamplerKind;
        using K = KernelSpecialization;
        namespace G = Glassier::Kernels;
        KernelRegistry::Register(DrawKernel("uber_copy", 1, 0, G::UberCopyVert(), G::UberCopyFrag(), kCopyBindings,
                                            S::ClampToEdgeNoMip, K::None, 2));
        // The elements bind no sampler; they carry texture function 1's, the copy's.
        for (std::uint8_t image = 20; image <= 22; ++image)
            KernelRegistry::Register(DrawKernel(kSdfElementNames[image - 20], 1, image, G::UberCopyVert(), G::UberSdfElementFrag(),
                                                kSdfEffectBindings, S::ClampToEdgeNoMip, K::Uber, 2));
        // An element drawn from its contents (image function 46): the image bound at unit 0, sampled.
        KernelRegistry::Register(DrawKernel("sdf_element_46", 1, 46, G::UberCopyVert(), G::UberSdfElementImageFrag(), kSdfEffectFieldBindings,
                                            S::ClampToEdgeLinearMip, K::Uber, 2));
        for (std::uint8_t tf = 67; tf <= 68; ++tf) {
            KernelRegistry::Register(DrawKernel(kSdfEffectNames[tf - 67][0], tf, 0, G::UberCopyVert(),
                                                G::UberSdfEffectBlendedFieldFrag(), kSdfEffectFieldBindings,
                                                S::ClampToEdgeLinearMip, K::Uber, 2));
            for (std::uint8_t image = 20; image <= 22; ++image)
                KernelRegistry::Register(DrawKernel(kSdfEffectNames[tf - 67][image - 19], tf, image, G::UberCopyVert(),
                                                    G::UberSdfEffectBlendedFrag(), kSdfEffectBindings, S::ClampToEdgeLinearMip,
                                                    K::Uber, 2));
        }
        // The shadows (63, and 64 punched out by their shape), always over a field, and the lone lobe of light (65).
        KernelRegistry::Register(DrawKernel("sdf_shadow_field", 63, 0, G::UberCopyVert(), G::UberSdfEffectBlendedFieldFrag(),
                                            kSdfEffectFieldBindings, S::ClampToEdgeLinearMip, K::Uber, 2));
        KernelRegistry::Register(DrawKernel("sdf_shadow_punchout_field", 64, 0, G::UberCopyVert(), G::UberSdfEffectBlendedFieldFrag(),
                                            kSdfEffectFieldBindings, S::ClampToEdgeLinearMip, K::Uber, 2));
        KernelRegistry::Register(DrawKernel(kSdfGlassHighlightNames[0], 65, 0, G::UberCopyVert(), G::UberSdfEffectBlendedFieldFrag(),
                                            kSdfEffectFieldBindings, S::ClampToEdgeLinearMip, K::Uber, 2));
        for (std::uint8_t image = 20; image <= 22; ++image)
            KernelRegistry::Register(DrawKernel(kSdfGlassHighlightNames[image - 19], 65, image, G::UberCopyVert(), G::UberSdfEffectBlendedFrag(),
                                                kSdfEffectBindings, S::ClampToEdgeLinearMip, K::Uber, 2));
        KernelRegistry::Register(DrawKernel(kSdfFillNames[0], 60, 0, G::UberCopyVert(), G::UberSdfFillFieldFrag(),
                                            kSdfFillFieldBindings, S::ClampToEdgeLinearMip, K::Uber, 2));
        KernelRegistry::Register(DrawKernel(kSdfGradientNames[0], 61, 0, G::UberCopyVert(), G::UberSdfGradientBlendedFieldFrag(),
                                            kSdfGradientFieldBindings, S::ClampToEdgeLinearMip, K::Uber, 2));
        for (const std::uint8_t image : {0, 20, 21, 22}) {
            Kernel vibrant = DrawKernel(kSdfGradientVibrantNames[image == 0 ? 0 : image - 19], 61, image, G::UberCopyVert(),
                                        image == 0 ? G::UberSdfGradientVibrantFieldFrag() : G::UberSdfGradientVibrantFrag(),
                                        image == 0 ? std::span<const KernelBinding>(kSdfGradientVibrantFieldBindings) : std::span<const KernelBinding>(kSdfGradientVibrantBindings),
                                        S::ClampToEdgeLinearMip, K::Uber, 2);
            vibrant.blend = 43;
            KernelRegistry::Register(vibrant);
        }
        // The contour gradient (texture function 62): the field's coordinate and the effect layer's rect (three vertex attributes).
        KernelRegistry::Register(DrawKernel(kSdfContourNames[0], 62, 0, G::UberContourVert(), G::UberSdfContourFieldFrag(),
                                            kSdfFillFieldBindings, S::ClampToEdgeLinearMip, K::Uber, 3));
        for (std::uint8_t image = 20; image <= 22; ++image)
            KernelRegistry::Register(DrawKernel(kSdfContourNames[image - 19], 62, image, G::UberContourVert(), G::UberSdfContourFrag(),
                                                kSdfFillBindings, S::ClampToEdgeLinearMip, K::Uber, 3));
        for (std::uint8_t image = 20; image <= 22; ++image) {
            KernelRegistry::Register(DrawKernel(kSdfFillNames[image - 19], 60, image, G::UberCopyVert(), G::UberSdfFillFrag(),
                                                kSdfFillBindings, S::ClampToEdgeLinearMip, K::Uber, 2));
            KernelRegistry::Register(DrawKernel(kSdfGradientNames[image - 19], 61, image, G::UberCopyVert(),
                                                G::UberSdfGradientBlendedFrag(), kSdfGradientBindings, S::ClampToEdgeLinearMip,
                                                K::Uber, 2));
        }
        KernelRegistry::Register(DrawKernel("variable_blur_downsample", 39, 0, G::DownsampleBlurVert(),
                                            G::VariableBlurDownsampleFrag(), kDownsampleBindings, S::ClampToZeroNearestMip,
                                            K::None, 2));
        KernelRegistry::Register(DrawKernel("variable_blur_clamp_downsample", 40, 0, G::DownsampleBlurVert(),
                                            G::VariableBlurClampDownsampleFrag(), kDownsampleBindings, S::ClampToZeroNearestMip,
                                            K::None, 2));
        // The source is read linear between levels; the mask, of one level, clamped and linear, as its own sampler reads it.
        KernelRegistry::Register(DrawKernel("variable_blur", 41, 0, G::VariableBlurVert(), G::VariableBlurFrag(), kForegroundBindings,
                                            S::ClampToEdgeLinearMip, K::None, 3));
        // The Gaussian blur's passes: taken as the copy's sampler (BlurSurfaceFilter, not read; see GlassSamplerOf).
        KernelRegistry::Register(DrawKernel("downsample_4", 27, 0, G::DownsampleBlurVert(), G::Downsample4Frag(),
                                            kGaussianBlurBindings, S::ClampToEdgeNoMip, K::None, 2));
        KernelRegistry::Register(DrawKernel("downsample_6", 28, 0, G::DownsampleBlurVert(), G::Downsample6Frag(),
                                            kGaussianBlurBindings, S::ClampToEdgeNoMip, K::None, 2));
        KernelRegistry::Register(DrawKernel("upsample", 30, 0, G::DownsampleBlurVert(), G::UpsampleFrag(),
                                            kGaussianBlurBindings, S::ClampToEdgeNoMip, K::None, 2));
        KernelRegistry::Register(DrawKernel("downsample_8", 29, 0, G::DownsampleBlurVert(), G::Downsample8Frag(),
                                            kGaussianBlurBindings, S::ClampToEdgeNoMip, K::None, 2));
        for (std::uint8_t tf = 33; tf <= 38; ++tf)
            KernelRegistry::Register(DrawKernel(kNarrowBlurNames[tf - 33], tf, 0, G::DownsampleBlurVert(), G::NarrowBlurFrag(),
                                                kGaussianBlurBindings, S::ClampToEdgeNoMip, K::NarrowWidth, 2));
        KernelRegistry::Register(DrawKernel("single_pass_blur_3", 45, 0, G::DownsampleBlurVert(), G::SinglePassBlur3Frag(),
                                            kGaussianBlurBindings, S::ClampToEdgeNoMip, K::None, 2));
        for (std::uint8_t variant = 0; variant < 8; ++variant) {
            KernelRegistry::Register(DrawKernel(kBackgroundNames[variant], static_cast<std::uint8_t>(70 + variant), 0,
                                                G::VariableBlurVert(), G::GlassBackgroundFrag(), kBackgroundBindings,
                                                S::ClampToEdgeLinearMip, K::GlassVariant, 3));
            KernelRegistry::Register(DrawKernel(kBackgroundSdfNames[variant], static_cast<std::uint8_t>(78 + variant), 0,
                                                G::SdfFilterVert(), G::GlassBackgroundSdfFrag(), kBackgroundSdfBindings,
                                                S::ClampToEdgeLinearMip, K::GlassVariant, 3));
        }
        KernelRegistry::Register(DrawKernel("glass_foreground", 86, 0, G::VariableBlurVert(), G::GlassForegroundFrag(),
                                            kForegroundBindings, S::ClampToEdgeLinearMip, K::None, 3));
        KernelRegistry::Register(DrawKernel("glass_foreground_sdf", 87, 0, G::SdfFilterVert(), G::GlassForegroundSdfFrag(),
                                            kForegroundSdfBindings, S::ClampToEdgeLinearMip, K::None, 3));
        // The layer graph's uber function: keyed by name (its texture and image functions are the Spec's, not the record's).
        Kernel uberFixed = DrawKernel("uber_fixed", 1, 0, G::UberFixedVert(), G::UberFixedFrag(), kUberFixedBindings,
                                      S::ClampToEdgeNoMip, K::UberFixed, 4);
        uberFixed.textureFunction = 0xFF;
        KernelRegistry::Register(uberFixed);
        Kernel uberFixedDest = DrawKernel("uber_fixed_dest", 1, 0, G::UberFixedVert(), G::UberFixedDestFrag(),
                                          kUberFixedDestBindings, S::ClampToEdgeNoMip, K::UberFixed, 4);
        uberFixedDest.textureFunction = 0xFF;
        KernelRegistry::Register(uberFixedDest);
        Kernel uberFixedBackdrop = DrawKernel("uber_fixed_backdrop", 1, 0, G::UberFixedVert(), G::UberFixedBackdropFrag(),
                                              kUberFixedBackdropBindings, S::ClampToEdgeNoMip, K::UberFixed, 4);
        uberFixedBackdrop.textureFunction = 0xFF;
        KernelRegistry::Register(uberFixedBackdrop);
        KernelRegistry::Register(ComputeKernel("GlassStoreTexels", G::GlassStoreTexelsComp(), kStorage2, kStoreTexelsConstants));
        KernelRegistry::Register(ComputeKernel("ScreenTexels", G::ScreenTexelsComp(), kStorage2, 12));
        KernelRegistry::Register(ComputeKernel("PresentWhite", G::PresentWhiteComp(), kStorage1, 12));
        KernelRegistry::Register(ComputeKernel("TexelChanges", G::TexelChangesComp(), kStorage3, 8));
        KernelRegistry::Register(ComputeKernel("SumLuma", G::SumLumaComp(), kStorage2, 12));
        KernelRegistry::Register(ComputeKernel("PathField", G::PathFieldComp(), kStorage2, 64));
        KernelRegistry::Register(ComputeKernel("LinearHalves", G::LinearHalvesComp(), kStorage3, kLinearHalvesConstants));
        KernelRegistry::Register(ComputeKernel("DestinationHalves", G::DestinationHalvesComp(), kStorage6, kDestinationHalvesConstants));
        KernelRegistry::Register(ComputeKernel("OverHalves", G::OverHalvesComp(), kStorage4, 8));
        KernelRegistry::Register(ComputeKernel("WindowTexels", G::WindowTexelsComp(), kStorage4, kDestinationHalvesConstants));
        KernelRegistry::Register(ComputeKernel("iconRender", G::IconRenderComp(), kStorage2, 4));
    });
}

} // namespace Glassier::Render
