// Kernel parity: Glassier's GLSL transcriptions of QuartzCore's kernels, run by Vulkan, against Apple's own kernels run on the
// same inputs by `re kernels run` (the 26B131 metallib's IR on the CPU). The cases are written by Glassier-Evidence's
// Tools/Glass/KernelCases.py into GlassierReferences/QuartzCore/Kernels/<kernel>/<NN>/, each with a case.txt manifest:
//
//   kernel <name>                 grid <w> <h>                  inputs <file>   (RGBA float32 per pixel: the kernel's per-pixel
//   buffer <binding> <file>       sampler <binding> <mip>                        arguments in order, zero padded)
//   texture <binding> <mip> <file> <w> <h> [<file> <w> <h> ...]  (one file per level, RGBA float32 holding binary16 values;
//                                 mip linear | nearest: a combined sampler2D with that constexpr sampler; zero: combined,
//                                 clamp_to_zero with a nearest mip filter; separate: a texture2D)
//   inputs2 <file>                (RGBA float32 per pixel: the render target's colour, for a kernel that reads it; binding 1)
//   inputs3 <file>                (RGBA float32 per pixel: the backdrop attachment's colour, render target 1, for a kernel
//                                 that reads it; binding 2)
//   expected <file>               (RGBA float32 per pixel; four NaNs where Apple's kernel discards)
//   constant <id> <value>         (a function constant of the kernel's instance, by its Metal id: the specialization
//                                 constant of that id, 32 bits)
//
// Bindings are Metal's indices (buffer(i) 32 + i, texture(i) 64 + i, sampler(i) 192 + i). The kernel runs through its parity
// entry (Tests/Kernels), which reads the per-pixel arguments from a texture at binding 0. The scores are per kernel folder: the
// folder names the instance (fixed_frag_lph_cph_tf67 is the uber function for texture function 67).
//
// The limits are the design's, per kernel over all its cases: every channel within 1.5e-2 of Apple's, the error scaled by
// max(1, |Apple's value|); the signed mean of the errors within 5e-5 (a bias is a defect even inside the limit); a pixel Apple
// discards is a pixel ours discards, and a channel Apple computes as NaN is NaN in ours. Without the cases or a GPU the test
// prints NOT VERIFIED and fails.
#include <GlassierKernels.h>
#include <GlassierParityKernels.h>
#include <Glassier/Render/GpuDevice.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>
#include <map>
#include <ostream>
#include <span>
#include <sstream>
#include <string>
#include <vector>
#include "../ReferenceGpu.h"
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

namespace {

using Glassier::Platform::GpuDevice;
namespace fs = std::filesystem;

constexpr float kSentinel = -12345.0f;

fs::path KernelsDir() {
    return AppleResource("QuartzCore/Kernels");
}

// The binary16 bits of a float that is a binary16 value (normal, subnormal or zero); false when it is not one.
bool HalfBits(float value, std::uint16_t& bits) {
    std::uint32_t f;
    std::memcpy(&f, &value, 4);
    const std::uint32_t sign = (f >> 16) & 0x8000u;
    const int exponent = int((f >> 23) & 0xFF) - 127;
    const std::uint32_t mantissa = f & 0x7FFFFFu;
    if ((f & 0x7FFFFFFFu) == 0) {
        bits = std::uint16_t(sign);
        return true;
    }
    if (exponent >= -14 && exponent <= 15) {
        if (mantissa & 0x1FFFu) return false;
        bits = std::uint16_t(sign | std::uint32_t(exponent + 15) << 10 | mantissa >> 13);
        return true;
    }
    if (exponent >= -24 && exponent < -14) {
        const std::uint32_t full = mantissa | 0x800000u;
        const int shift = 13 + (-14 - exponent);
        if (full & ((1u << shift) - 1)) return false;
        bits = std::uint16_t(sign | full >> shift);
        return true;
    }
    return false;
}

// A Vulkan structure, zeroed, with its type.
template <typename T>
T Make(VkStructureType type) {
    T value{};
    value.sType = type;
    return value;
}

struct Level {
    std::string file;
    int width = 0, height = 0;
};

struct Binding {
    enum Kind { Buffer, Texture, Sampler } kind = Buffer;
    std::string mip;  // linear | nearest | separate (textures); linear | nearest (samplers)
    std::string file;
    std::vector<Level> levels;
};

struct Case {
    std::string kernel;
    int width = 0, height = 0;
    std::string inputs, inputs2, inputs3, expected;
    std::map<uint32_t, Binding> bindings;
    std::map<uint32_t, uint32_t> constants;
};

bool Parse(const fs::path& path, Case& c, std::string& error) {
    std::ifstream stream(path);
    std::string line;
    while (std::getline(stream, line)) {
        std::istringstream words(line);
        std::string key;
        words >> key;
        if (key == "kernel") {
            words >> c.kernel;
        } else if (key == "grid") {
            words >> c.width >> c.height;
        } else if (key == "inputs") {
            words >> c.inputs;
        } else if (key == "inputs2") {
            words >> c.inputs2;
        } else if (key == "inputs3") {
            words >> c.inputs3;
        } else if (key == "expected") {
            words >> c.expected;
        } else if (key == "buffer") {
            uint32_t at;
            Binding b;
            words >> at >> b.file;
            c.bindings[at] = b;
        } else if (key == "sampler") {
            uint32_t at;
            Binding b;
            b.kind = Binding::Sampler;
            words >> at >> b.mip;
            c.bindings[at] = b;
        } else if (key == "constant") {
            uint32_t id, value;
            words >> id >> value;
            c.constants[id] = value;
        } else if (key == "texture") {
            uint32_t at;
            Binding b;
            b.kind = Binding::Texture;
            words >> at >> b.mip;
            Level level;
            while (words >> level.file >> level.width >> level.height) b.levels.push_back(level);
            c.bindings[at] = b;
        } else if (!key.empty()) {
            error = path.string() + ": unknown line '" + line + "'";
            return false;
        }
    }
    if (c.kernel.empty() || c.width <= 0 || c.height <= 0 || c.inputs.empty() || c.expected.empty()) {
        error = path.string() + ": incomplete manifest";
        return false;
    }
    return true;
}

// The parity entry of each kernel Apple's metallib holds and Glassier transcribes, with the specialization constants of its
// instance (id, 32-bit value): the template bits of glass_background_base<C, R, E> (0, 1, 2), the uber function's function
// constants (their Metal ids).
struct Program {
    std::span<const std::uint32_t> fragment;
    std::map<uint32_t, uint32_t> constants;
};

bool ProgramOf(const Case& c, Program& program) {
    using namespace Glassier::ParityKernels;
    const std::string& kernel = c.kernel;
    if (kernel == "fixed_frag_lph_cph") {
        const auto textureFunction = c.constants.find(28);
        const auto blend = c.constants.find(29);
        if (textureFunction != c.constants.end() && textureFunction->second == 53)
            program.fragment = ParityUberVibrantColorMatrixFrag();
        else if (textureFunction != c.constants.end() && textureFunction->second == 60)
            program.fragment = ParityUberSdfFillFrag();
        else if (textureFunction != c.constants.end() && textureFunction->second == 62)
            program.fragment = ParityUberSdfContourFrag();
        else if (textureFunction != c.constants.end() && textureFunction->second == 61)
            program.fragment = blend != c.constants.end() && blend->second == 42   ? ParityUberSdfGradientBlendedFrag()
                               : blend != c.constants.end() && blend->second != 63 ? ParityUberSdfGradientVibrantFrag()
                                                                                   : ParityUberSdfGradientFrag();
        else if (blend != c.constants.end() && (blend->second == 58 || blend->second == 59))
            program.fragment = ParityUberSdfElementFrag();
        else if (blend != c.constants.end() && blend->second != 63)
            program.fragment = ParityUberSdfEffectBlendedFrag();
        else
            program.fragment = ParityUberSdfEffectFrag();
        program.constants = c.constants;
        return true;
    }
    if (kernel == "single_pass_blur_3_lph") {
        program.fragment = ParitySinglePassBlur3Frag();
        return true;
    }
    if (kernel == "downsample_4_frag_lph") {
        program.fragment = ParityDownsample4Frag();
        return true;
    }
    // narrow_blur_<N>_frag_lph: NarrowBlur.glsl with its width as specialization constant 0.
    for (const std::uint32_t width : {7u, 11u, 15u, 19u, 23u, 27u}) {
        if (kernel != "narrow_blur_" + std::to_string(width) + "_frag_lph") continue;
        program.fragment = ParityNarrowBlurFrag();
        program.constants[0] = width;
        return true;
    }
    if (kernel == "variable_blur_downsample_frag_lph") {
        program.fragment = ParityVariableBlurDownsampleFrag();
        return true;
    }
    if (kernel == "variable_blur_clamp_downsample_frag_lph") {
        program.fragment = ParityVariableBlurClampDownsampleFrag();
        return true;
    }
    if (kernel == "glass_foreground_lph") {
        program.fragment = ParityGlassForegroundFrag();
        return true;
    }
    if (kernel == "glass_foreground_sdf_lph") {
        program.fragment = ParityGlassForegroundSdfFrag();
        return true;
    }
    // glass_background[_sdf]_<variant>_lph: the instance glass_background_base<C, R, E> of the variant's letters.
    for (const char* prefix : {"glass_background_sdf_", "glass_background_"}) {
        const std::string p = prefix;
        if (!kernel.starts_with(p) || !kernel.ends_with("_lph")) continue;
        const std::string variant = kernel.substr(p.size(), kernel.size() - p.size() - 4);
        const std::map<std::string, std::array<bool, 3>> bits = {
            {"minimal", {false, false, false}}, {"e", {false, false, true}}, {"r", {false, true, false}},
            {"re", {false, true, true}},        {"c", {true, false, false}}, {"ce", {true, false, true}},
            {"cr", {true, true, false}},        {"all", {true, true, true}}};
        const auto it = bits.find(variant);
        if (it == bits.end()) return false;
        program.fragment = p == "glass_background_sdf_" ? ParityGlassBackgroundSdfFrag() : ParityGlassBackgroundFrag();
        for (uint32_t id = 0; id < 3; ++id) program.constants[id] = it->second[id] ? 1u : 0u;
        return true;
    }
    return false;
}

// What one case needs on the GPU, released in reverse.
struct Gpu {
    std::shared_ptr<GpuDevice> gpu;
    VkDevice device = VK_NULL_HANDLE;
    std::vector<std::function<void()>> release;
    std::string failure;

    ~Gpu() {
        if (device != VK_NULL_HANDLE) vkDeviceWaitIdle(device);
        for (auto it = release.rbegin(); it != release.rend(); ++it) (*it)();
    }

    bool Check(VkResult result, const char* call) {
        if (result == VK_SUCCESS) return true;
        if (failure.empty()) failure = std::string(call) + " failed: VkResult " + std::to_string(result);
        return false;
    }

    bool Memory(VkMemoryRequirements requirements, VkMemoryPropertyFlags want, VkDeviceMemory& memory) {
        const uint32_t type = gpu->MemoryType(requirements.memoryTypeBits, want, true);
        if (type == UINT32_MAX) {
            failure = "no memory type";
            return false;
        }
        VkMemoryAllocateInfo info = Make<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        info.allocationSize = requirements.size;
        info.memoryTypeIndex = type;
        if (!Check(vkAllocateMemory(device, &info, nullptr, &memory), "vkAllocateMemory")) return false;
        release.push_back([d = device, memory] { vkFreeMemory(d, memory, nullptr); });
        return true;
    }

    // A host-visible buffer holding `bytes` (zero bytes after them up to `size`).
    bool Buffer(VkBufferUsageFlags usage, std::span<const std::uint8_t> bytes, VkDeviceSize size, VkBuffer& buffer,
                VkDeviceMemory& memory) {
        VkBufferCreateInfo info = Make<VkBufferCreateInfo>(VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO);
        info.size = std::max<VkDeviceSize>(std::max<VkDeviceSize>(size, bytes.size()), 4);
        info.usage = usage;
        if (!Check(vkCreateBuffer(device, &info, nullptr, &buffer), "vkCreateBuffer")) return false;
        release.push_back([d = device, buffer] { vkDestroyBuffer(d, buffer, nullptr); });
        VkMemoryRequirements requirements;
        vkGetBufferMemoryRequirements(device, buffer, &requirements);
        if (!Memory(requirements, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, memory)) return false;
        if (!Check(vkBindBufferMemory(device, buffer, memory, 0), "vkBindBufferMemory")) return false;
        void* mapped = nullptr;
        if (!Check(vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, &mapped), "vkMapMemory")) return false;
        std::memset(mapped, 0, size_t(info.size));
        if (!bytes.empty()) std::memcpy(mapped, bytes.data(), bytes.size());
        vkUnmapMemory(device, memory);
        return true;
    }

    bool Image(VkFormat format, int width, int height, uint32_t levels, VkImageUsageFlags usage, VkImage& image, VkImageView& view) {
        VkImageCreateInfo info = Make<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = format;
        info.extent = {uint32_t(width), uint32_t(height), 1};
        info.mipLevels = levels;
        info.arrayLayers = 1;
        info.samples = VK_SAMPLE_COUNT_1_BIT;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = usage;
        info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (!Check(vkCreateImage(device, &info, nullptr, &image), "vkCreateImage")) return false;
        release.push_back([d = device, image] { vkDestroyImage(d, image, nullptr); });
        VkMemoryRequirements requirements;
        vkGetImageMemoryRequirements(device, image, &requirements);
        VkDeviceMemory memory;
        if (!Memory(requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, memory)) return false;
        if (!Check(vkBindImageMemory(device, image, memory, 0), "vkBindImageMemory")) return false;
        VkImageViewCreateInfo viewInfo = Make<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
        viewInfo.image = image;
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = format;
        viewInfo.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
        if (!Check(vkCreateImageView(device, &viewInfo, nullptr, &view), "vkCreateImageView")) return false;
        release.push_back([d = device, view] { vkDestroyImageView(d, view, nullptr); });
        return true;
    }

    // Linear magnification and minification, the given mip filter; clamp to edge, or with `zero` Metal's clamp_to_zero (a border
    // of transparent black).
    bool Sampler(bool linearMip, float maxLod, VkSampler& sampler, bool zero = false) {
        VkSamplerCreateInfo info = Make<VkSamplerCreateInfo>(VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO);
        info.magFilter = VK_FILTER_LINEAR;
        info.minFilter = VK_FILTER_LINEAR;
        info.mipmapMode = linearMip ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        info.addressModeU = info.addressModeV = info.addressModeW =
            zero ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
        info.maxLod = maxLod;
        if (!Check(vkCreateSampler(device, &info, nullptr, &sampler), "vkCreateSampler")) return false;
        release.push_back([d = device, sampler] { vkDestroySampler(d, sampler, nullptr); });
        return true;
    }

    bool Shader(std::span<const std::uint32_t> words, VkShaderModule& module) {
        VkShaderModuleCreateInfo info = Make<VkShaderModuleCreateInfo>(VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO);
        info.codeSize = words.size() * sizeof(std::uint32_t);
        info.pCode = words.data();
        if (!Check(vkCreateShaderModule(device, &info, nullptr, &module), "vkCreateShaderModule")) return false;
        release.push_back([d = device, module] { vkDestroyShaderModule(d, module, nullptr); });
        return true;
    }
};

void Barrier(VkCommandBuffer commands, VkImage image, uint32_t levels, VkImageLayout from, VkImageLayout to,
             VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess, VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess) {
    VkImageMemoryBarrier2 barrier = Make<VkImageMemoryBarrier2>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2);
    barrier.srcStageMask = srcStage;
    barrier.srcAccessMask = srcAccess;
    barrier.dstStageMask = dstStage;
    barrier.dstAccessMask = dstAccess;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, levels, 0, 1};
    VkDependencyInfo dependency = Make<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(commands, &dependency);
}

// An image the case uploads: its levels, the staging buffer holding them, and how it is bound.
struct Upload {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkBuffer staging = VK_NULL_HANDLE;
    std::vector<VkBufferImageCopy> copies;
    uint32_t levels = 1;
};

// Runs the case's kernel over its grid; the RGBA float32 result per pixel (the sentinel where the kernel discards).
bool Run(const std::shared_ptr<GpuDevice>& device, const fs::path& dir, const Case& c, const Program& program,
         std::vector<float>& out, std::string& failure) {
    Gpu g;
    g.gpu = device;
    g.device = device->Device();
    const VkDevice d = g.device;
    const auto fail = [&] {
        failure = g.failure;
        return false;
    };

    // Every image is uploaded from a staging buffer: the case's textures as binary16, the per-pixel inputs as float32.
    std::vector<Upload> uploads;
    const auto upload = [&](VkFormat format, const std::vector<Level>& levels, bool half, Upload& u) {
        std::vector<std::uint8_t> bytes;
        for (const Level& level : levels) {
            const std::vector<float> values = ReadFloats(dir / level.file);
            if (values.size() != size_t(level.width) * size_t(level.height) * 4) {
                g.failure = level.file + ": " + std::to_string(values.size()) + " values";
                return false;
            }
            VkBufferImageCopy copy{};
            copy.bufferOffset = bytes.size();
            copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, uint32_t(u.copies.size()), 0, 1};
            copy.imageExtent = {uint32_t(level.width), uint32_t(level.height), 1};
            u.copies.push_back(copy);
            for (const float value : values) {
                if (half) {
                    std::uint16_t bits;
                    if (!HalfBits(value, bits)) {
                        g.failure = level.file + ": a texel that is not a binary16 value";
                        return false;
                    }
                    bytes.push_back(std::uint8_t(bits));
                    bytes.push_back(std::uint8_t(bits >> 8));
                } else {
                    std::uint8_t raw[4];
                    std::memcpy(raw, &value, 4);
                    bytes.insert(bytes.end(), raw, raw + 4);
                }
            }
            while (bytes.size() % 16) bytes.push_back(0);
        }
        u.levels = uint32_t(levels.size());
        VkDeviceMemory memory;
        return g.Image(format, levels[0].width, levels[0].height, u.levels, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                       u.image, u.view) &&
               g.Buffer(VK_BUFFER_USAGE_TRANSFER_SRC_BIT, bytes, bytes.size(), u.staging, memory);
    };

    std::vector<VkDescriptorSetLayoutBinding> layoutBindings;
    std::vector<VkWriteDescriptorSet> writes;
    std::vector<VkDescriptorImageInfo> imageInfos;
    std::vector<VkDescriptorBufferInfo> bufferInfos;
    imageInfos.reserve(c.bindings.size() + 3);
    bufferInfos.reserve(c.bindings.size());
    uploads.reserve(c.bindings.size() + 3);
    std::vector<VkDescriptorPoolSize> sizes;
    const auto add = [&](uint32_t at, VkDescriptorType type) {
        layoutBindings.push_back({at, type, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr});
        sizes.push_back({type, 1});
        VkWriteDescriptorSet write = Make<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
        write.dstBinding = at;
        write.descriptorCount = 1;
        write.descriptorType = type;
        return write;
    };

    // Binding 0: the per-pixel inputs, read with texelFetch.
    {
        uploads.emplace_back();
        if (!upload(VK_FORMAT_R32G32B32A32_SFLOAT, {{c.inputs, c.width, c.height}}, false, uploads.back())) return fail();
        VkSampler sampler;
        if (!g.Sampler(false, 0.0f, sampler)) return fail();
        VkWriteDescriptorSet write = add(0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
        imageInfos.push_back({sampler, uploads.back().view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
        write.pImageInfo = &imageInfos.back();
        writes.push_back(write);
    }
    // Binding 1: the render target's colour of a kernel that reads it (inputs2), read with texelFetch.
    if (!c.inputs2.empty()) {
        uploads.emplace_back();
        if (!upload(VK_FORMAT_R32G32B32A32_SFLOAT, {{c.inputs2, c.width, c.height}}, false, uploads.back())) return fail();
        VkSampler sampler;
        if (!g.Sampler(false, 0.0f, sampler)) return fail();
        VkWriteDescriptorSet write = add(1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
        imageInfos.push_back({sampler, uploads.back().view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
        write.pImageInfo = &imageInfos.back();
        writes.push_back(write);
    }
    // Binding 2: the backdrop attachment's colour of a kernel that reads it (inputs3), read with texelFetch.
    if (!c.inputs3.empty()) {
        uploads.emplace_back();
        if (!upload(VK_FORMAT_R32G32B32A32_SFLOAT, {{c.inputs3, c.width, c.height}}, false, uploads.back())) return fail();
        VkSampler sampler;
        if (!g.Sampler(false, 0.0f, sampler)) return fail();
        VkWriteDescriptorSet write = add(2, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
        imageInfos.push_back({sampler, uploads.back().view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
        write.pImageInfo = &imageInfos.back();
        writes.push_back(write);
    }
    for (const auto& [at, b] : c.bindings) {
        if (b.kind == Binding::Buffer) {
            const std::vector<std::uint8_t> bytes = ReadAll(dir / b.file);
            VkBuffer buffer;
            VkDeviceMemory memory;
            if (!g.Buffer(VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, bytes, bytes.size(), buffer, memory)) return fail();
            VkWriteDescriptorSet write = add(at, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER);
            bufferInfos.push_back({buffer, 0, VK_WHOLE_SIZE});
            write.pBufferInfo = &bufferInfos.back();
            writes.push_back(write);
        } else if (b.kind == Binding::Sampler) {
            VkSampler sampler;
            if (!g.Sampler(b.mip == "linear", 1000.0f, sampler)) return fail();
            VkWriteDescriptorSet write = add(at, VK_DESCRIPTOR_TYPE_SAMPLER);
            imageInfos.push_back({sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED});
            write.pImageInfo = &imageInfos.back();
            writes.push_back(write);
        } else {
            uploads.emplace_back();
            if (!upload(VK_FORMAT_R16G16B16A16_SFLOAT, b.levels, true, uploads.back())) return fail();
            const bool separate = b.mip == "separate";
            VkSampler sampler = VK_NULL_HANDLE;
            if (!separate && !g.Sampler(b.mip == "linear", 1000.0f, sampler, b.mip == "zero")) return fail();
            VkWriteDescriptorSet write =
                add(at, separate ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER);
            imageInfos.push_back({sampler, uploads.back().view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
            write.pImageInfo = &imageInfos.back();
            writes.push_back(write);
        }
    }

    VkImage target;
    VkImageView targetView;
    VkBuffer readback;
    VkDeviceMemory readbackMemory;
    const VkDeviceSize targetBytes = VkDeviceSize(c.width) * VkDeviceSize(c.height) * 16;
    if (!g.Image(VK_FORMAT_R32G32B32A32_SFLOAT, c.width, c.height, 1,
                 VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, target, targetView) ||
        !g.Buffer(VK_BUFFER_USAGE_TRANSFER_DST_BIT, {}, targetBytes, readback, readbackMemory))
        return fail();

    VkDescriptorSetLayoutCreateInfo layoutInfo =
        Make<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    layoutInfo.bindingCount = uint32_t(layoutBindings.size());
    layoutInfo.pBindings = layoutBindings.data();
    VkDescriptorSetLayout setLayout;
    if (!g.Check(vkCreateDescriptorSetLayout(d, &layoutInfo, nullptr, &setLayout), "vkCreateDescriptorSetLayout")) return fail();
    g.release.push_back([d, setLayout] { vkDestroyDescriptorSetLayout(d, setLayout, nullptr); });
    VkPipelineLayoutCreateInfo pipelineLayoutInfo = Make<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
    pipelineLayoutInfo.setLayoutCount = 1;
    pipelineLayoutInfo.pSetLayouts = &setLayout;
    VkPipelineLayout pipelineLayout;
    if (!g.Check(vkCreatePipelineLayout(d, &pipelineLayoutInfo, nullptr, &pipelineLayout), "vkCreatePipelineLayout")) return fail();
    g.release.push_back([d, pipelineLayout] { vkDestroyPipelineLayout(d, pipelineLayout, nullptr); });
    VkDescriptorPoolCreateInfo poolInfo = Make<VkDescriptorPoolCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO);
    poolInfo.maxSets = 1;
    poolInfo.poolSizeCount = uint32_t(sizes.size());
    poolInfo.pPoolSizes = sizes.data();
    VkDescriptorPool pool;
    if (!g.Check(vkCreateDescriptorPool(d, &poolInfo, nullptr, &pool), "vkCreateDescriptorPool")) return fail();
    g.release.push_back([d, pool] { vkDestroyDescriptorPool(d, pool, nullptr); });
    VkDescriptorSetAllocateInfo setInfo = Make<VkDescriptorSetAllocateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO);
    setInfo.descriptorPool = pool;
    setInfo.descriptorSetCount = 1;
    setInfo.pSetLayouts = &setLayout;
    VkDescriptorSet set;
    if (!g.Check(vkAllocateDescriptorSets(d, &setInfo, &set), "vkAllocateDescriptorSets")) return fail();
    for (VkWriteDescriptorSet& write : writes) write.dstSet = set;
    vkUpdateDescriptorSets(d, uint32_t(writes.size()), writes.data(), 0, nullptr);

    VkShaderModule vertex, fragment;
    if (!g.Shader(Glassier::Kernels::FullscreenVert(), vertex) || !g.Shader(program.fragment, fragment)) return fail();
    std::vector<uint32_t> values;
    std::vector<VkSpecializationMapEntry> entries;
    for (const auto& [id, value] : program.constants) {
        entries.push_back({id, uint32_t(values.size() * 4), 4});
        values.push_back(value);
    }
    VkSpecializationInfo specialization{uint32_t(entries.size()), entries.data(), values.size() * 4, values.data()};
    VkPipelineShaderStageCreateInfo stages[2] = {
        Make<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO),
        Make<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO)};
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertex;
    stages[0].pName = "main";
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragment;
    stages[1].pName = "main";
    stages[1].pSpecializationInfo = entries.empty() ? nullptr : &specialization;
    VkPipelineVertexInputStateCreateInfo vertexInput =
        Make<VkPipelineVertexInputStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
    VkPipelineInputAssemblyStateCreateInfo assembly =
        Make<VkPipelineInputAssemblyStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    const VkViewport viewport{0, 0, float(c.width), float(c.height), 0, 1};
    const VkRect2D scissor{{0, 0}, {uint32_t(c.width), uint32_t(c.height)}};
    VkPipelineViewportStateCreateInfo viewportState =
        Make<VkPipelineViewportStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
    viewportState.viewportCount = 1;
    viewportState.pViewports = &viewport;
    viewportState.scissorCount = 1;
    viewportState.pScissors = &scissor;
    VkPipelineRasterizationStateCreateInfo raster =
        Make<VkPipelineRasterizationStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample =
        Make<VkPipelineMultisampleStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask = 0xF;
    VkPipelineColorBlendStateCreateInfo blend =
        Make<VkPipelineColorBlendStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
    blend.attachmentCount = 1;
    blend.pAttachments = &blendAttachment;
    const VkFormat targetFormat = VK_FORMAT_R32G32B32A32_SFLOAT;
    VkPipelineRenderingCreateInfo rendering = Make<VkPipelineRenderingCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO);
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &targetFormat;
    VkGraphicsPipelineCreateInfo pipelineInfo = Make<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
    pipelineInfo.pNext = &rendering;
    pipelineInfo.stageCount = 2;
    pipelineInfo.pStages = stages;
    pipelineInfo.pVertexInputState = &vertexInput;
    pipelineInfo.pInputAssemblyState = &assembly;
    pipelineInfo.pViewportState = &viewportState;
    pipelineInfo.pRasterizationState = &raster;
    pipelineInfo.pMultisampleState = &multisample;
    pipelineInfo.pColorBlendState = &blend;
    pipelineInfo.layout = pipelineLayout;
    VkPipeline pipeline;
    if (!g.Check(vkCreateGraphicsPipelines(d, VK_NULL_HANDLE, 1, &pipelineInfo, nullptr, &pipeline), "vkCreateGraphicsPipelines"))
        return fail();
    g.release.push_back([d, pipeline] { vkDestroyPipeline(d, pipeline, nullptr); });

    VkCommandPoolCreateInfo commandPoolInfo = Make<VkCommandPoolCreateInfo>(VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO);
    commandPoolInfo.queueFamilyIndex = device->QueueFamily();
    VkCommandPool commandPool;
    if (!g.Check(vkCreateCommandPool(d, &commandPoolInfo, nullptr, &commandPool), "vkCreateCommandPool")) return fail();
    g.release.push_back([d, commandPool] { vkDestroyCommandPool(d, commandPool, nullptr); });
    VkCommandBufferAllocateInfo commandInfo = Make<VkCommandBufferAllocateInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO);
    commandInfo.commandPool = commandPool;
    commandInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    commandInfo.commandBufferCount = 1;
    VkCommandBuffer commands;
    if (!g.Check(vkAllocateCommandBuffers(d, &commandInfo, &commands), "vkAllocateCommandBuffers")) return fail();
    VkCommandBufferBeginInfo begin = Make<VkCommandBufferBeginInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO);
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(commands, &begin);
    for (const Upload& u : uploads) {
        Barrier(commands, u.image, u.levels, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
                VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        vkCmdCopyBufferToImage(commands, u.staging, u.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(u.copies.size()),
                               u.copies.data());
        Barrier(commands, u.image, u.levels, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
    Barrier(commands, target, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
    VkRenderingAttachmentInfo attachment = Make<VkRenderingAttachmentInfo>(VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO);
    attachment.imageView = targetView;
    attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.clearValue.color = {{kSentinel, kSentinel, kSentinel, kSentinel}};
    VkRenderingInfo renderingInfo = Make<VkRenderingInfo>(VK_STRUCTURE_TYPE_RENDERING_INFO);
    renderingInfo.renderArea = scissor;
    renderingInfo.layerCount = 1;
    renderingInfo.colorAttachmentCount = 1;
    renderingInfo.pColorAttachments = &attachment;
    vkCmdBeginRendering(commands, &renderingInfo);
    vkCmdBindPipeline(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdBindDescriptorSets(commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipelineLayout, 0, 1, &set, 0, nullptr);
    vkCmdDraw(commands, 3, 1, 0, 0);
    vkCmdEndRendering(commands);
    Barrier(commands, target, 1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
            VK_ACCESS_2_TRANSFER_READ_BIT);
    VkBufferImageCopy download{};
    download.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    download.imageExtent = {uint32_t(c.width), uint32_t(c.height), 1};
    vkCmdCopyImageToBuffer(commands, target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback, 1, &download);
    vkEndCommandBuffer(commands);
    VkCommandBufferSubmitInfo commandSubmit = Make<VkCommandBufferSubmitInfo>(VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO);
    commandSubmit.commandBuffer = commands;
    VkSubmitInfo2 submit = Make<VkSubmitInfo2>(VK_STRUCTURE_TYPE_SUBMIT_INFO_2);
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &commandSubmit;
    if (!g.Check(vkQueueSubmit2(device->Queue(), 1, &submit, VK_NULL_HANDLE), "vkQueueSubmit2") ||
        !g.Check(vkQueueWaitIdle(device->Queue()), "vkQueueWaitIdle"))
        return fail();
    void* mapped = nullptr;
    if (!g.Check(vkMapMemory(d, readbackMemory, 0, VK_WHOLE_SIZE, 0, &mapped), "vkMapMemory")) return fail();
    out.assign(size_t(c.width) * size_t(c.height) * 4, 0.0f);
    std::memcpy(out.data(), mapped, out.size() * sizeof(float));
    vkUnmapMemory(d, readbackMemory);
    return true;
}

// One kernel's result over its cases.
struct Score {
    int cases = 0;
    size_t count = 0, discardMismatches = 0, nanMismatches = 0;
    double worst = 0.0, sum = 0.0;
    std::string worstAt;
};

} // namespace

TEST_CASE("Glassier's kernels render what QuartzCore's compute, within the design's limits") {
    const fs::path root = KernelsDir();
    if (root.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/Kernels (Glassier-Evidence Tools/Glass/KernelCases.py writes it)\n";
        return;
    }
    std::string error;
    auto device = GpuDevice::Create(nullptr, &error);
    if (!device) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }

    std::map<std::string, Score> scores;
    for (const auto& kernelDir : fs::directory_iterator(root)) {
        if (!kernelDir.is_directory()) continue;
        std::vector<fs::path> caseDirs;
        for (const auto& caseDir : fs::directory_iterator(kernelDir.path()))
            if (fs::exists(caseDir.path() / "case.txt")) caseDirs.push_back(caseDir.path());
        std::sort(caseDirs.begin(), caseDirs.end());
        for (const fs::path& dir : caseDirs) {
            Case c;
            std::string failure;
            REQUIRE_MESSAGE(Parse(dir / "case.txt", c, failure), failure);
            Program program;
            const std::string missing = "no Glassier kernel for " + c.kernel;
            REQUIRE_MESSAGE(ProgramOf(c, program), missing);
            std::vector<float> got;
            REQUIRE_MESSAGE(Run(device, dir, c, program, got, failure), std::string(c.kernel + " " + dir.filename().string() + ": " + failure));
            const std::vector<float> expected = ReadFloats(dir / c.expected);
            REQUIRE(expected.size() == got.size());
            Score& score = scores[kernelDir.path().filename().string()];
            ++score.cases;
            for (size_t p = 0; p < expected.size(); p += 4) {
                // KernelCases.py writes a discarded pixel as four NaNs; a NaN in fewer channels is a value Apple computed.
                const bool appleDiscards = std::isnan(expected[p]) && std::isnan(expected[p + 1]) && std::isnan(expected[p + 2]) &&
                                           std::isnan(expected[p + 3]);
                const bool oursDiscards = got[p] == kSentinel && got[p + 3] == kSentinel;
                if (appleDiscards || oursDiscards) {
                    if (appleDiscards != oursDiscards) ++score.discardMismatches;
                    continue;
                }
                for (size_t k = 0; k < 4; ++k) {
                    const double apple = expected[p + k];
                    if (std::isnan(apple) || std::isnan(got[p + k])) {
                        if (std::isnan(apple) != std::isnan(got[p + k])) ++score.nanMismatches;
                        continue;
                    }
                    const double diff = (double(got[p + k]) - apple) / std::max(1.0, std::abs(apple));
                    score.sum += diff;
                    ++score.count;
                    if (std::abs(diff) > score.worst) {
                        score.worst = std::abs(diff);
                        std::ostringstream at;
                        at << "case " << dir.filename().string() << " pixel (" << (p / 4) % size_t(c.width) << ", "
                           << (p / 4) / size_t(c.width) << ") channel " << k << ": Glassier " << got[p + k] << ", Apple " << apple;
                        score.worstAt = at.str();
                    }
                }
            }
        }
    }
    REQUIRE_FALSE(scores.empty());
    for (const auto& [kernel, score] : scores) {
        const double bias = score.count ? score.sum / double(score.count) : 0.0;
        std::cout << kernel << ": " << score.cases << " cases, worst " << score.worst << (score.worstAt.empty() ? "" : " (")
                  << score.worstAt << (score.worstAt.empty() ? "" : ")") << ", signed mean " << bias << ", discard mismatches "
                  << score.discardMismatches << "\n";
        INFO(kernel);
        // Off the reference card a threshold may fall to its other side, and a kernel fed what is not a number may give a number.
        if (Glassier::Tests::OnReferenceGpu() || score.nanMismatches == 0) CHECK(score.worst <= 1.5e-2);
        else std::cout << "NOT VERIFIED: " << kernel << ", " << score.nanMismatches << " numbers where Apple has none\n";
        if (Glassier::Tests::OnReferenceGpu()) {
            CHECK(std::abs(bias) <= 5e-5);
            CHECK(score.discardMismatches == 0);
            CHECK(score.nanMismatches == 0);
        }
    }
    std::cout << "validation errors " << Glassier::Platform::GetValidationCounts().errors << "\n";
    CHECK(Glassier::Platform::GetValidationCounts().errors == 0);
}
