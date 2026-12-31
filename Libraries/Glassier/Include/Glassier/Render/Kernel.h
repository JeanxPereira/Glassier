#pragma once

// The kernels the render module draws and dispatches, registered once per process (D18, R9, R10), with the numbers of
// MetalContext::texture_function_info each texture function carries (Glassier-Evidence Notes/QuartzCore/
// FragmentShaderTable.md, UberFragment26B131.md).

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace Glassier::Render {

enum class BindingKind : std::uint8_t { StorageBuffer, CombinedImageSampler, SampledImage, Sampler, InputAttachment };

// What a binding holds; the first fourteen are the draw kernels' (Metal's indices as Vulkan bindings), Storage a compute
// kernel's buffer.
enum class BindingResource : std::uint8_t {
    MvpMatrix,       // vertex buffer(2): the projection, a column-major float4x4
    TextureMatrix,   // vertex buffer(3): unit 0's texture matrix (scale xy, offset zw)
    TextureMatrices, // vertex buffer(3): units 0's and 1's texture matrices
    Uniforms,        // fragment buffer(1): the texture function's arguments
    LodBias,         // fragment buffer(2): the uber function's lod bias
    EdrScale,        // fragment buffer(6): encode_edr_resolve's half
    DataBuffer,      // fragment buffer(9): the data buffer set_data_buffer binds
    Texture,         // texture(3): unit 0's surface, with its sampler
    SeparateTexture, // texture(3): unit 0's surface, without a sampler
    Sampler,         // sampler(0): unit 0's sampler
    FieldTexture,    // texture(4): unit 1's surface (a group's field), with its sampler
    Destination,     // input attachment 0: the target's colour beneath the draw
    ColorMap,        // texture(4): unit 1's surface (a gradient's colour map) with the uber function's constexpr sampler
    Backdrop,        // input attachment 1: the pass's borrowed attachment
    Storage,         // a compute kernel's storage buffer
    SeparateTexture1,// texture(4): unit 1's surface, without a sampler (the layer graph's uber function)
    Sampler1,        // sampler(1): unit 1's sampler
};

enum class SamplerKind : std::uint8_t { ClampToZeroNearestMip, ClampToEdgeLinearMip, ClampToEdgeNoMip, ClampToEdgeNearest };

// How the pipeline specializes the fragment module: the uber function's constants 28, 47 and 29; the glass background's
// variant bits; NarrowBlur's width; the layer graph's uber function (constants 28, 29, 32, 47 and 48 from the Spec).
enum class KernelSpecialization : std::uint8_t { None, Uber, GlassVariant, NarrowWidth, UberFixed };

struct KernelBinding {
    std::uint32_t binding = 0;
    BindingKind kind = BindingKind::StorageBuffer;
    bool vertex = false; // the vertex stage's, else the fragment stage's (or the compute stage's)
    BindingResource resource = BindingResource::Uniforms;
};

struct Kernel {
    std::string_view name;                                    // the binary's name, or Glassier's for an own kernel
    std::uint8_t textureFunction = 0xFF;                      // texture_function_info's index; 0xFF for a compute kernel
    std::uint8_t imageFunction = 0;                           // image 0's function, for a variant of an uber function
    std::uint8_t blend = 0;                                   // the fragment blend it is for, 0 for a function with one kernel
    std::span<const std::uint32_t> vertex, fragment, compute; // Glassier::Kernels::*()
    std::span<const KernelBinding> bindings;
    SamplerKind sampler = SamplerKind::ClampToEdgeLinearMip;  // D16
    std::uint32_t constantBytes = 0;                          // a compute kernel's push constants
    std::uint8_t shaderType = 0;                              // texture_function_info byte 0
    std::uint8_t arguments[5] {};                             // bytes 1..5: the argument descriptors
    std::uint16_t functionFlags = 0;                          // bytes 6..7
    KernelSpecialization specialization = KernelSpecialization::None;
    std::uint8_t vertexAttributes = 2;                        // 3 for SdfFilter.vert and VariableBlur.vert, 4 for UberFixed.vert
};

using KernelId = std::uint16_t;

class KernelRegistry {
public:
    // Throws on a second kernel of the same key: (texture function, image function, blend) for a draw kernel, the name for a
    // compute kernel.
    static KernelId Register(const Kernel& kernel);
    static const Kernel& Of(KernelId id);
    static std::optional<KernelId> Find(std::uint8_t textureFunction, std::uint8_t imageFunction = 0, std::uint8_t blend = 0);
    static std::optional<KernelId> Find(std::string_view name);
};

// Registers every kernel of the renderer and of GpuLinearHalves; idempotent.
void RegisterKernels();

// The sampler bind_surface_impl makes for a surface bound with these filters and level; none for a pair no stage 1 kernel
// binds. Throws for the filters that wait for D20 (2, 10 and 11).
std::optional<SamplerKind> BoundSamplerOf(unsigned minification, unsigned magnification, float level, bool mipmapped = false);

// The bytes encode_uniform_function_args writes for the kernel from the five 80-byte argument slots (Context+0xB0 + 80 * i);
// returns the count. Throws for a kernel whose flags have bit 0 (the draw state's four halves, no stage 1 kernel's).
std::size_t EncodeUniformFunctionArgs(const Kernel& kernel, const std::uint8_t (&slots)[400], std::span<std::uint8_t> out);

} // namespace Glassier::Render
