#include <Glassier/Render/Kernel.h>

#include <cstring>
#include <deque>
#include <mutex>
#include <stdexcept>
#include <string>

namespace Glassier::Render {

namespace {

// The registered kernels; a deque keeps every record where it is as more are added.
struct Registry {
    std::mutex lock;
    std::deque<Kernel> kernels;
};

//@own: the process's registry
Registry& TheRegistry() {
    static Registry registry;
    return registry;
}

//@own: IEEE binary16 from a float, rounded to nearest even (FCVT H, S under the default rounding mode)
std::uint16_t HalfOf(float value) {
    std::uint32_t f;
    std::memcpy(&f, &value, 4);
    const std::uint32_t sign = (f >> 16) & 0x8000u;
    const std::uint32_t magnitude = f & 0x7FFFFFFFu;
    if (magnitude >= 0x7F800000u) return static_cast<std::uint16_t>(sign | 0x7C00u | (magnitude > 0x7F800000u ? 0x200u : 0u));
    if (magnitude >= 0x477FF000u) return static_cast<std::uint16_t>(sign | 0x7C00u);   // rounds past 65504
    if (magnitude < 0x38800000u) {                                                      // below the least normal half
        if (magnitude < 0x33000000u) return static_cast<std::uint16_t>(sign);
        const std::uint32_t mantissa = (magnitude & 0x7FFFFFu) | 0x800000u;
        const int shift = 126 - static_cast<int>(magnitude >> 23);
        const std::uint32_t kept = mantissa >> shift;
        const std::uint32_t rest = mantissa & ((1u << shift) - 1u);
        const std::uint32_t half = 1u << (shift - 1);
        const std::uint32_t rounded = kept + ((rest > half || (rest == half && (kept & 1u))) ? 1u : 0u);
        return static_cast<std::uint16_t>(sign | rounded);
    }
    const std::uint32_t biased = magnitude - 0x38000000u;   // exponent rebased from 127 to 15
    const std::uint32_t kept = biased >> 13;
    const std::uint32_t rest = biased & 0x1FFFu;
    const std::uint32_t rounded = kept + ((rest > 0x1000u || (rest == 0x1000u && (kept & 1u))) ? 1u : 0u);
    return static_cast<std::uint16_t>(sign | rounded);
}

} // namespace

//@own: D18: an open registry in place of texture_function_info's fixed table, so a later port adds an entry
KernelId KernelRegistry::Register(const Kernel& kernel) {
    Registry& registry = TheRegistry();
    std::lock_guard guard(registry.lock);
    for (const Kernel& other : registry.kernels) {
        const bool sameKey = kernel.textureFunction != 0xFF && other.textureFunction == kernel.textureFunction &&
                             other.imageFunction == kernel.imageFunction && other.blend == kernel.blend;
        if (sameKey || other.name == kernel.name)
            throw std::logic_error("KernelRegistry: a second kernel for texture function " +
                                   std::to_string(kernel.textureFunction) + ", image function " +
                                   std::to_string(kernel.imageFunction) + " (" + std::string(kernel.name) + ")");
    }
    registry.kernels.push_back(kernel);
    return static_cast<KernelId>(registry.kernels.size() - 1);
}

//@own: D18: an open registry in place of texture_function_info's fixed table, so a later port adds an entry
const Kernel& KernelRegistry::Of(KernelId id) {
    Registry& registry = TheRegistry();
    std::lock_guard guard(registry.lock);
    if (id >= registry.kernels.size()) throw std::out_of_range("KernelRegistry: no kernel " + std::to_string(id));
    return registry.kernels[id];
}

//@own: D18: an open registry in place of texture_function_info's fixed table, so a later port adds an entry
std::optional<KernelId> KernelRegistry::Find(std::uint8_t textureFunction, std::uint8_t imageFunction, std::uint8_t blend) {
    Registry& registry = TheRegistry();
    std::lock_guard guard(registry.lock);
    for (std::size_t i = 0; i < registry.kernels.size(); ++i)
        if (registry.kernels[i].textureFunction == textureFunction && registry.kernels[i].imageFunction == imageFunction &&
            registry.kernels[i].blend == blend && textureFunction != 0xFF)
            return static_cast<KernelId>(i);
    return std::nullopt;
}

//@own: D18: an open registry in place of texture_function_info's fixed table, so a later port adds an entry
std::optional<KernelId> KernelRegistry::Find(std::string_view name) {
    Registry& registry = TheRegistry();
    std::lock_guard guard(registry.lock);
    for (std::size_t i = 0; i < registry.kernels.size(); ++i)
        if (registry.kernels[i].name == name) return static_cast<KernelId>(i);
    return std::nullopt;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext17bind_surface_implEPNS0_7SurfaceEijNS0_13TextureFilterES4_f
std::optional<SamplerKind> BoundSamplerOf(unsigned minification, unsigned magnification, float level, bool mipmapped) {
    // CG §Binding an image: a texture's filter 11 binds 2, 10 binds 1 and 2 binds 1 without mips; the mipmapped filters
    // wait for D20 (stage 2). R6, get_sampler: filter 2 on a mipmapped record is the linear min and mag filter with a linear mip
    // filter (the glass kernels' sampler, which also clamps to the edge); the caller binds 1 for a record that is not mipmapped.
    for (unsigned filter : {minification, magnification})
        if (filter == 10 || filter == 11 || (filter == 2 && !(mipmapped && minification == 2 && magnification == 1)))
            throw std::logic_error("BoundSamplerOf: filter " + std::to_string(filter) + " waits for D20");
    // The read key has no level (get_sampler keys on min & 3, mag & 3, edge, mipmapped, anisotropy); today's kernels that
    // pass an explicit level sample that level themselves, so none is made for them (own).
    if (level != 0.0f) return std::nullopt;
    if (minification == 2) return SamplerKind::ClampToEdgeLinearMip;
    // A surface is always clamped: bind_surface_impl stores no edge mode.
    if (minification == 1 && magnification == 1) return SamplerKind::ClampToEdgeNoMip;
    if (minification == 0 && magnification == 0) return SamplerKind::ClampToEdgeNearest;
    return std::nullopt;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext28encode_uniform_function_argsERPvPbRKNS1_14FragmentShader4SpecERN1X11DebugStreamE
std::size_t EncodeUniformFunctionArgs(const Kernel& kernel, const std::uint8_t (&slots)[400], std::span<std::uint8_t> out) {
    // Flag bit 0 writes half4(state +24..+39) first (UF §Function arguments; texture functions 8, 9 and 56).
    if ((kernel.functionFlags & 1) != 0)
        throw std::logic_error("EncodeUniformFunctionArgs: the draw state's halves (flag bit 0, UF Function arguments) are "
                               "not ported");
    std::size_t at = 0;
    for (std::size_t slot = 0; slot < 5; ++slot) {
        const std::uint8_t descriptor = kernel.arguments[slot];
        if ((descriptor & 0x78) == 0) break;
        const std::size_t components = descriptor & 7u;
        const std::size_t count = ((descriptor >> 3) & 0xFu) * components;
        const std::uint8_t* source = slots + 80 * slot;
        if ((descriptor & 0x80) != 0) {
            // halves, aligned to two bytes a component
            const std::size_t unit = 2 * components;
            at = (at + unit - 1) / unit * unit;
            for (std::size_t k = 0; k < count; ++k) {
                float value;
                std::memcpy(&value, source + 4 * k, 4);
                const std::uint16_t half = HalfOf(value);
                std::memcpy(out.data() + at + 2 * k, &half, 2);
            }
            at += count << 1;
        } else {
            const std::size_t unit = 4 * components;
            at = (at + unit - 1) / unit * unit;
            std::memcpy(out.data() + at, source, 4 * count);
            at += count << 2;
        }
    }
    return at;
}

} // namespace Glassier::Render
