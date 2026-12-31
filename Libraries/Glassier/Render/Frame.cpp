#include "ContextImpl.h"
#include "Uber.h"

#include "Material/Blur/GaussianBlur.h"
#include "Material/Filter/ClippedArray.h"
#include <Glassier/Material/HighlightGroup.h>
#include <Glassier/Material/KeyFillHighlight.h>
#include "Material/SdfEffect/ShadowAndHighlight.h"
#include "Material/Tint/TintDraw.h"
#include <Glassier/Render/GpuSurface.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cmath>
#include <cstring>
#include <exception>
#include <limits>
#include <stdexcept>
#include <vector>

namespace Glassier::Render {

namespace {

namespace F = Material::Filter;

//@own: a Vulkan structure, zeroed, with its type
template <typename T>
T Zeroed(VkStructureType type) {
    T value {};
    value.sType = type;
    return value;
}

//@own: the level a pushed surface is drawn at, state bits 1..5
std::uint32_t LevelOf(const Surface& surface) {
    return (surface.state >> 1) & 0x1Fu;
}

//@own: the bytes of one texel of a surface format
std::uint64_t TexelBytes(PixelFormat format) {
    return format == PixelFormat::Bgra8Unorm ? 4 : 8;
}

//@own: whether a rectangle lies inside a level of a surface and is not empty
bool InsideLevel(const Surface& surface, std::uint32_t level, const Bounds& region) {
    const std::int32_t w = std::max(1, surface.width >> level), h = std::max(1, surface.height >> level);
    return level < surface.levels && region.x >= 0 && region.y >= 0 && region.w > 0 && region.h > 0 && region.x + region.w <= w &&
           region.y + region.h <= h;
}

constexpr std::uint8_t kTextureFunctionCopy = 1;
constexpr std::uint8_t kTextureFunctionVariableBlurDownsample = 39, kTextureFunctionVariableBlurClampDownsample = 40, kTextureFunctionVariableBlur = 41;

//@own: the texture functions of the Gaussian blur's and the downsample's kernels: downsample_4, 6 and 8 (27 to 29), upsample (30), narrow_blur_7..27 (33..38), single_pass_blur_3 (45)
bool IsGaussianBlurFunction(std::uint8_t textureFunction) {
    return (textureFunction >= Material::Blur::kTextureFunctionDownsample4 && textureFunction <= 30) ||
           (textureFunction >= Material::Blur::kTextureFunctionNarrowBlur7 &&
            textureFunction <= Material::Blur::kTextureFunctionNarrowBlur27) ||
           textureFunction == Material::Blur::kTextureFunctionSinglePassBlur;
}

//@own: IEEE binary16 from a float, rounded to nearest even (FCVT H, S under the default rounding mode)
std::uint16_t HalfOf(float value) {
    const std::uint32_t f = std::bit_cast<std::uint32_t>(value);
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

// The projection MetalContext::update_projection_matrix writes for a target that is neither rotated (Surface+0x12C bit
// 0x200) nor flipped (bit 0x100), column-major; Metal's y points up in clip space, which the negative-height viewport of
// Draw keeps.
//@re D QuartzCore __ZN2CA3OGL12MetalContext24update_projection_matrixEv
void ProjectionOf(const F::Surface& target, float (&m)[16]) {
    const float v7 = static_cast<float>(target.origin_x);
    const float v8 = static_cast<float>(target.width + target.origin_x);
    const float v5 = static_cast<float>(target.origin_y);
    const float v6 = static_cast<float>(target.height + target.origin_y);
    const float v9 = 1.0f / (v8 - v7);
    const float v10 = 1.0f / (v6 - v5);
    std::fill(std::begin(m), std::end(m), 0.0f);
    m[0] = v9 + v9;
    m[12] = -((v8 + v7) * v9);
    m[5] = v10 * -2.0f;
    m[13] = v10 * (v6 + v5);
    m[15] = 1.0f;
}

// encode_uniform_image_arg (0x18df600e0) for one image whose function is an analytic field (20, 21 or 22: outside the mask
// 0x3FFFFF8FFFFF, no RenderState at the draw record's +376): image_function_info[2 f + 1] float4s (2 for 20, 3 for 21 and
// 22) of the image's 48 bytes at the draw record's +0x190 (the SdfFragmentUniforms emit_sdf_bounds wrote with its vertex
// flag) into the first of the Uniform's two 48-byte image slots; the rest of the 96 bytes zero. False for another function.
//@re D QuartzCore __ZN2CA3OGL12MetalContext24encode_uniform_image_argERKNS1_14FragmentShader4SpecERPvPbRN1X11DebugStreamE
bool EncodeUniformImageArg(std::uint8_t imageFunction, const F::SdfFragmentUniforms& record, std::uint8_t (&out)[96]) {
    std::memset(out, 0, sizeof out);
    std::size_t float4s = 0;
    if (imageFunction == 20) float4s = 2;
    if (imageFunction == 21 || imageFunction == 22) float4s = 3;
    // 46, an element's contents: one float4, which LayerNode::apply wrote at the image's +400 (one - zero, zero, n, g).
    if (imageFunction == 46) float4s = 1;
    // Image function 0, a sample: image_function_info's entry (0x18e1060ec) has none of the bits 0x10, 0x20 and 0x40 and
    // the function is in the mask, so nothing is written for it.
    if (imageFunction == 0) return true;
    if (float4s == 0) return false;
    std::memcpy(out, &record, 16 * float4s);
    return true;
}

// A pyramid (+156 bit 1, create_variable_blur_mip_surface's mark) is sampled through its levels 0..+104 (the max mip
// level it filled) when its image has more, as a recycled one may (0x200 matches a surface of more levels); any other
// surface through its whole image.
//@own: the reader of +104 at bind is not read; stage 1 changes no pixel, so a recycled pyramid samples the levels it filled
VkImageView SampledView(Context::Impl& impl, const Surface& surface, SurfaceRecord& record) {
    const std::uint32_t filled = std::uint32_t {surface.highestLevelFilled} + 1;
    if ((surface.marks & 0x2u) != 0 && filled < surface.levels) return impl.Above(record, filled);
    return record.whole;
}

} // namespace

//@own: the frame of one context, with an empty array of its own storage, indexed (six indices a quad)
Frame::Frame(Context& context)
    : context_(context), vertices_(4096), indices_(Material::Filter::ArrayState::kIndexCapacityAfterFlush + 8) {
    array.vertices = vertices_.data();
    array.vertex_capacity = vertices_.size();
    array.index_storage = indices_.data();
    array.indexed = 1;
    ArrayStart();
}

//@own: the frame's stack and attachment forgotten when it begins and ends
void Frame::Reset() {
    for (Surface* surface : below_)
        if (surface != nullptr) surface->state &= ~0x3Eu;
    if (current_ != nullptr) current_->state &= ~0x3Eu;
    below_.clear();
    current_ = attached_ = under_ = nullptr;
    attachedLevel_ = 0;
    rendering_ = false;
    render_target = nullptr;
    buffers_.clear();
    dataBuffer_ = nullptr;
    units_[0] = Unit {};
    units_[1] = Unit {};
    borrowed_ = passBorrowed_ = nullptr;
    ArrayStart();
}

//@re D QuartzCore __ZN2CA3OGL7Context12push_surfaceEPNS0_7SurfaceEbjj
void Frame::PushSurface(Surface* surface, bool clear, std::uint32_t reasons, std::uint32_t level) {
    (void)reasons;   // the reasons feed Core Animation's statistics only
    assert(surface != nullptr && context_.impl_->recordOf.contains(surface));
    assert(surface != current_);
    if (clear && (surface->state & kClean) == 0) surface->state |= kClearPending;
    below_.push_back(current_);
    current_ = surface;
    surface->state = (surface->state & ~0x3Eu) | ((level & 0x1Fu) << 1);
    render_target = surface;
}

//@re D QuartzCore __ZN2CA3OGL7Context11pop_surfaceEv
void Frame::PopSurface() {
    if (current_ == nullptr) return;
    if ((current_->state & kClearPending) != 0 && current_ != attached_) PrepareDestination(0);
    current_->state &= ~0x3Eu;
    current_ = below_.empty() ? nullptr : below_.back();
    if (!below_.empty()) below_.pop_back();
    render_target = current_;
}

//@re D QuartzCore __ZN2CA3OGL13render_layersERNS0_8RendererEPNS0_5LayerEj
void Frame::AttachCurrent() {
    if (current_ == nullptr) return;
    if (attached_ != current_ || attachedLevel_ != LevelOf(*current_)) PrepareDestination(0);
}

//@re D QuartzCore __ZN2CA3OGL7Context20prepare_destination_ENS1_23PrepareDestinationHintsE
void Frame::PrepareDestination(std::uint32_t hints) {
    if (current_ == nullptr) return;
    const std::uint32_t level = LevelOf(*current_);
    if (SetSurface(current_, level, hints)) ++context_.impl_->statistics.passes;
    attached_ = current_;
    attachedLevel_ = level;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext11set_surfaceEPNS0_7SurfaceENS0_7Context23PrepareDestinationHintsE
bool Frame::SetSurface(Surface* surface, std::uint32_t level, std::uint32_t hints) {
    if (surface == attached_ && level == attachedLevel_) return false;
    StopEncoders();
    attached_ = surface;
    attachedLevel_ = level;
    if ((surface->state & kClearPending) != 0 && (hints & 1u) == 0) StartRenderEncoder();
    return true;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext20start_render_encoderEPNS0_12MetalSurfaceEb
bool Frame::StartRenderEncoder() {
    Context::Impl& impl = *context_.impl_;
    if (impl.pool->FlushDue()) {
        impl.pool->DeferSinceMark();
        if (!context_.Flush(FrameEnd::Submit, nullptr)) return false;
    }
    if (rendering_) return true;
    if (attached_ == nullptr) {
        if (impl.failure.empty()) impl.failure = "a pass with no target";
        return false;
    }
    std::string error;
    if (!context_.StartCommandBuffer(&error)) {
        if (impl.failure.empty()) impl.failure = error;
        return false;
    }
    Surface& surface = *attached_;
    SurfaceRecord& record = *impl.recordOf.at(&surface);
    impl.Used(record);
    const std::uint32_t state = surface.state;
    const bool clear = (state & kClearPending) != 0;
    const bool load = !clear && (state & kHasContents) != 0;
    VkRenderingAttachmentInfo attachment = Zeroed<VkRenderingAttachmentInfo>(VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO);
    attachment.imageView = record.attachments[attachedLevel_];
    attachment.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    attachment.loadOp = clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : load ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.clearValue.color = {{0.0f, 0.0f, 0.0f, 0.0f}};
    VkRenderingAttachmentInfo attachments[2] = {attachment,
                                                Zeroed<VkRenderingAttachmentInfo>(VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO)};
    if (borrowed_ != nullptr) {
        // Metal's memoryless attachment: loaded as its writer left it, not kept after the pass.
        SurfaceRecord& lent = *impl.recordOf.at(borrowed_);
        impl.Used(lent);
        attachments[1].imageView = lent.attachments[0];
        attachments[1].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
        attachments[1].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        attachments[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    }
    VkRenderingInfo info = Zeroed<VkRenderingInfo>(VK_STRUCTURE_TYPE_RENDERING_INFO);
    info.renderArea = {{0, 0},
                       {std::max(1u, static_cast<std::uint32_t>(surface.usedWidth) >> attachedLevel_),
                        std::max(1u, static_cast<std::uint32_t>(surface.usedHeight) >> attachedLevel_)}};
    info.layerCount = 1;
    info.colorAttachmentCount = borrowed_ != nullptr ? 2 : 1;
    info.pColorAttachments = attachments;
    vkCmdBeginRendering(impl.commands, &info);
    rendering_ = true;
    passBorrowed_ = borrowed_;
    ++impl.encoders;
    surface.state |= kHasContents;
    if (clear) {
        surface.state = (surface.state & ~0xE0000000u) | kHasContents | kClean;
        surface.clearedWidth = surface.usedWidth;
        surface.clearedHeight = surface.usedHeight;
    } else if (!load) {
        MarkSurface(&surface);   // marked_destination
    }
    return true;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext13stop_encodersEv
void Frame::StopEncoders() {
    if (!rendering_) return;
    Context::Impl& impl = *context_.impl_;
    vkCmdEndRendering(impl.commands);
    impl.Barrier();
    rendering_ = false;
}

//@re D QuartzCore __ZN2CA3OGL7Context14marked_surfaceEPNS0_7SurfaceE
void Frame::MarkSurface(Surface* surface) {
    surface->state = (surface->state & 0x3FFFFFFFu) | kHasContents;
    surface->seed = context_.impl_->seed;
}

//@own: no graphics state, no target and no borrowed attachment
bool Frame::AtRest() const {
    return current_ == nullptr && below_.empty() && gstate == nullptr && render_target == nullptr && borrowed_ == nullptr;
}

//@own: the four arenas of decision 4; Staging is the buffer pool's carve
std::optional<BufferRange> Frame::Allocate(Arena arena, std::uint64_t size, std::uint64_t alignment) {
    Context::Impl& impl = *context_.impl_;
    if (size == 0 || alignment == 0 || (alignment & (alignment - 1)) != 0) return std::nullopt;
    if (arena == Arena::Staging) {
        const std::optional<BufferPool::Carve> carve = impl.pool->AllocBytes(size, alignment);
        if (!carve) return std::nullopt;
        return BufferRange {Arena::Staging, carve->buffer.id, carve->offset, size};
    }
    if (arena == Arena::Constant) {
        // A device-local buffer of its own, kept for the context's life as CreateConstant's are; its bytes are what the
        // frame's commands write into it.
        constexpr VkMemoryPropertyFlags kDevice[1] = {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT};
        std::string error;
        const std::optional<std::uint32_t> made = impl.MakeArenaBuffer(
            size, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, kDevice, &error);
        if (!made) {
            if (impl.failure.empty()) impl.failure = error;
            return std::nullopt;
        }
        return BufferRange {Arena::Constant, *made, 0, size};
    }
    const bool read = arena == Arena::Read;
    std::uint32_t& current = read ? impl.read : impl.scratch;
    std::uint64_t& used = read ? impl.readUsed : impl.scratchUsed;
    const std::uint64_t align = std::max<std::uint64_t>(alignment, impl.storageAlignment);
    std::uint64_t start = (used + align - 1) & ~(align - 1);
    const auto it = impl.arenaBuffers.find(current);
    if (it == impl.arenaBuffers.end() || start + size > it->second.capacity) {
        // Made anew larger; the one it replaces is released once the command buffers that used it completed.
        const std::uint64_t old = it == impl.arenaBuffers.end() ? 0 : it->second.capacity;
        const std::uint64_t capacity = std::max(size, old * 2);
        constexpr VkMemoryPropertyFlags kVisible = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
        constexpr VkMemoryPropertyFlags kRead[3] = {
            kVisible | VK_MEMORY_PROPERTY_HOST_CACHED_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
            kVisible | VK_MEMORY_PROPERTY_HOST_CACHED_BIT, kVisible | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT};
        constexpr VkMemoryPropertyFlags kScratch[1] = {VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT};
        const VkBufferUsageFlags usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                                         VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        std::string error;
        const std::optional<std::uint32_t> made =
            read ? impl.MakeArenaBuffer(capacity, usage, kRead, &error) : impl.MakeArenaBuffer(capacity, usage, kScratch, &error);
        if (!made) {
            if (impl.failure.empty()) impl.failure = error;
            return std::nullopt;
        }
        if (it != impl.arenaBuffers.end()) impl.retired.push_back(current);
        current = *made;
        if (read) impl.readFlags = impl.arenaBuffers.at(*made).flags;
        start = 0;
    }
    used = start + size;
    return BufferRange {arena, current, start, size};
}

//@own: a staging range's bytes, host-visible and coherent
std::span<std::byte> Frame::Bytes(const BufferRange& staging) {
    Context::Impl& impl = *context_.impl_;
    if (staging.arena != Arena::Staging) return {};
    const auto it = impl.poolBuffers.find(staging.buffer);
    if (it == impl.poolBuffers.end()) return {};
    return {it->second.bytes + staging.offset, staging.size};
}

//@own: a compute pass of a registered kernel over storage ranges; it ends the open render pass as start_compute_encoder does (P5)
bool Frame::Dispatch(KernelId kernel, std::span<const BufferRange> buffers, std::span<const std::byte> constants,
                     std::uint32_t groupsX, std::uint32_t groupsY) {
    Context::Impl& impl = *context_.impl_;
    const Kernel& of = KernelRegistry::Of(kernel);
    if (buffers.size() != of.bindings.size() || constants.size() != of.constantBytes || groupsX == 0 || groupsY == 0) {
        if (impl.failure.empty()) impl.failure = "Dispatch: " + std::string(of.name) + " takes other buffers or constants";
        return false;
    }
    const ComputePipeline* pipeline = impl.PipelineOf(kernel);
    if (pipeline == nullptr) return false;
    StopEncoders();
    std::string error;
    if (!context_.StartCommandBuffer(&error)) {
        if (impl.failure.empty()) impl.failure = error;
        return false;
    }
    const VkDescriptorSet set = impl.SetOf(pipeline->set);
    if (set == VK_NULL_HANDLE) return false;
    std::vector<VkDescriptorBufferInfo> infos(buffers.size());
    std::vector<VkWriteDescriptorSet> writes(buffers.size());
    for (std::size_t i = 0; i < buffers.size(); ++i) {
        const VkBuffer buffer = impl.BufferOf(buffers[i]);
        if (buffer == VK_NULL_HANDLE) {
            if (impl.failure.empty()) impl.failure = "Dispatch: a range of no buffer";
            return false;
        }
        impl.Used(buffers[i]);
        infos[i] = {buffer, buffers[i].offset, buffers[i].size};
        writes[i] = Zeroed<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
        writes[i].dstSet = set;
        writes[i].dstBinding = of.bindings[i].binding;
        writes[i].descriptorCount = 1;
        writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[i].pBufferInfo = &infos[i];
    }
    vkUpdateDescriptorSets(impl.device, static_cast<std::uint32_t>(writes.size()), writes.data(), 0, nullptr);
    vkCmdBindPipeline(impl.commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline->pipeline);
    vkCmdBindDescriptorSets(impl.commands, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline->layout, 0, 1, &set, 0, nullptr);
    if (!constants.empty())
        vkCmdPushConstants(impl.commands, pipeline->layout, VK_SHADER_STAGE_COMPUTE_BIT, 0,
                           static_cast<std::uint32_t>(constants.size()), constants.data());
    vkCmdDispatch(impl.commands, groupsX, groupsY, 1);
    impl.FullBarrier();
    return true;
}

//@own: capture_in_place_backdrop's copy of the window into the backdrop: a blit of the same rectangle of level 0, converted between the formats, nearest
bool Frame::BlitSurface(const Surface* from, Surface* to, const Bounds& region) {
    Context::Impl& impl = *context_.impl_;
    if (from == nullptr || to == nullptr || !InsideLevel(*from, 0, region) || !InsideLevel(*to, 0, region)) {
        if (impl.failure.empty()) impl.failure = "BlitSurface: the rectangle is outside a surface";
        return false;
    }
    StopEncoders();
    std::string error;
    if (!context_.StartCommandBuffer(&error)) {
        if (impl.failure.empty()) impl.failure = error;
        return false;
    }
    SurfaceRecord& source = *impl.recordOf.at(from);
    SurfaceRecord& destination = *impl.recordOf.at(to);
    impl.Used(source);
    impl.Used(destination);
    VkImageBlit blit {};
    blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    blit.srcOffsets[0] = {region.x, region.y, 0};
    blit.srcOffsets[1] = {region.x + region.w, region.y + region.h, 1};
    blit.dstOffsets[0] = blit.srcOffsets[0];
    blit.dstOffsets[1] = blit.srcOffsets[1];
    vkCmdBlitImage(impl.commands, source.image, VK_IMAGE_LAYOUT_GENERAL, destination.image, VK_IMAGE_LAYOUT_GENERAL, 1, &blit,
                   VK_FILTER_NEAREST);
    impl.Barrier();
    MarkSurface(to);
    return true;
}

//@own: the blit encoder's buffer copy (copyFromBuffer:) over Vulkan: the bytes of one range into another
bool Frame::CopyBuffer(const BufferRange& from, const BufferRange& to) {
    Context::Impl& impl = *context_.impl_;
    const VkBuffer source = impl.BufferOf(from), destination = impl.BufferOf(to);
    if (source == VK_NULL_HANDLE || destination == VK_NULL_HANDLE || to.size < from.size) {
        if (impl.failure.empty()) impl.failure = "CopyBuffer: a range of no buffer, or too small";
        return false;
    }
    StopEncoders();
    std::string error;
    if (!context_.StartCommandBuffer(&error)) {
        if (impl.failure.empty()) impl.failure = error;
        return false;
    }
    impl.Used(from);
    impl.Used(to);
    const VkBufferCopy copy {from.offset, to.offset, from.size};
    vkCmdCopyBuffer(impl.commands, source, destination, 1, &copy);
    impl.FullBarrier();
    return true;
}

//@own: buffer and image copies Metal makes through blits of its own; they end the open pass (P5) and mark the target as a draw does
bool Frame::CopyToSurface(const BufferRange& from, Surface* to, const Bounds& region, std::uint32_t level) {
    Context::Impl& impl = *context_.impl_;
    const VkBuffer buffer = impl.BufferOf(from);
    if (to == nullptr || buffer == VK_NULL_HANDLE || !InsideLevel(*to, level, region) ||
        from.size < std::uint64_t {static_cast<std::uint32_t>(region.w)} * static_cast<std::uint32_t>(region.h) * TexelBytes(to->format)) {
        if (impl.failure.empty()) impl.failure = "CopyToSurface: the range or the rectangle does not fit the surface";
        return false;
    }
    StopEncoders();
    std::string error;
    if (!context_.StartCommandBuffer(&error)) {
        if (impl.failure.empty()) impl.failure = error;
        return false;
    }
    impl.Used(from);
    impl.Used(*impl.recordOf.at(to));
    VkBufferImageCopy copy {};
    copy.bufferOffset = from.offset;
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
    copy.imageOffset = {region.x, region.y, 0};
    copy.imageExtent = {static_cast<std::uint32_t>(region.w), static_cast<std::uint32_t>(region.h), 1};
    vkCmdCopyBufferToImage(impl.commands, buffer, impl.recordOf.at(to)->image, VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
    impl.Barrier();
    MarkSurface(to);
    // The texels carried in, for the contents' upload counter (own).
    impl.statistics.uploadedBytes += std::uint64_t {static_cast<std::uint32_t>(region.w)} * static_cast<std::uint32_t>(region.h) * TexelBytes(to->format);
    return true;
}

//NOT VERIFIED: the downsampling filter of generateMipmapsForTexture is the driver's, not in the corpus, CG Mip levels
//@own: generate_mipmaps_for_texture over Vulkan: a blit encoder's chain, each level the linear 2:1 blit of the one above
bool Frame::GenerateMipmaps(Surface* surface) {
    Context::Impl& impl = *context_.impl_;
    if (surface == nullptr || surface->levels < 2) return surface != nullptr;
    StopEncoders();
    std::string error;
    if (!context_.StartCommandBuffer(&error)) {
        if (impl.failure.empty()) impl.failure = error;
        return false;
    }
    SurfaceRecord& record = *impl.recordOf.at(surface);
    impl.Used(record);
    for (std::uint32_t level = 1; level < surface->levels; ++level) {
        VkImageBlit blit {};
        blit.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level - 1, 0, 1};
        blit.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
        blit.srcOffsets[1] = {std::max(1, surface->width >> (level - 1)), std::max(1, surface->height >> (level - 1)), 1};
        blit.dstOffsets[1] = {std::max(1, surface->width >> level), std::max(1, surface->height >> level), 1};
        vkCmdBlitImage(impl.commands, record.image, VK_IMAGE_LAYOUT_GENERAL, record.image, VK_IMAGE_LAYOUT_GENERAL, 1, &blit,
                       VK_FILTER_LINEAR);
        impl.Barrier();
    }
    MarkSurface(surface);
    return true;
}

//@own: buffer and image copies Metal makes through blits of its own; they end the open pass (P5) and mark the target as a draw does
bool Frame::CopyFromSurface(const Surface* from, std::uint32_t level, const Bounds& region, const BufferRange& to) {
    Context::Impl& impl = *context_.impl_;
    const VkBuffer buffer = impl.BufferOf(to);
    if (from == nullptr || buffer == VK_NULL_HANDLE || !InsideLevel(*from, level, region) ||
        to.size < std::uint64_t {static_cast<std::uint32_t>(region.w)} * static_cast<std::uint32_t>(region.h) * TexelBytes(from->format)) {
        if (impl.failure.empty()) impl.failure = "CopyFromSurface: the rectangle or the range does not fit";
        return false;
    }
    StopEncoders();
    std::string error;
    if (!context_.StartCommandBuffer(&error)) {
        if (impl.failure.empty()) impl.failure = error;
        return false;
    }
    SurfaceRecord& record = *impl.recordOf.at(from);
    impl.Used(to);
    impl.Used(record);
    VkBufferImageCopy copy {};
    copy.bufferOffset = to.offset;
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, 0, 1};
    copy.imageOffset = {region.x, region.y, 0};
    copy.imageExtent = {static_cast<std::uint32_t>(region.w), static_cast<std::uint32_t>(region.h), 1};
    vkCmdCopyImageToBuffer(impl.commands, record.image, VK_IMAGE_LAYOUT_GENERAL, buffer, 1, &copy);
    impl.FullBarrier();
    return true;
}

//@own: what D3D11 wrote into the present surface, copied into a surface the layers read
bool Frame::CopyFromPresent(Surface* to) {
    Context::Impl& impl = *context_.impl_;
    Platform::GpuSurface* present = impl.present;
    if (present == nullptr || to == nullptr || to->width != present->Width() || to->height != present->Height()) {
        if (impl.failure.empty()) impl.failure = "CopyFromPresent: no present surface, or the surface is not its size";
        return false;
    }
    StopEncoders();
    std::string error;
    if (!context_.StartCommandBuffer(&error)) {
        if (impl.failure.empty()) impl.failure = error;
        return false;
    }
    SurfaceRecord& record = *impl.recordOf.at(to);
    impl.Used(record);
    VkImageCopy copy {};
    copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.extent = {static_cast<std::uint32_t>(to->width), static_cast<std::uint32_t>(to->height), 1};
    vkCmdCopyImage(impl.commands, present->Image(), VK_IMAGE_LAYOUT_GENERAL, record.image, VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
    impl.Barrier();
    MarkSurface(to);
    return true;
}

//@own: what D3D11 wrote into the present surface, copied into a range a kernel reads
bool Frame::CopyFromPresent(const BufferRange& to, std::optional<Bounds> region) {
    Context::Impl& impl = *context_.impl_;
    Platform::GpuSurface* present = impl.present;
    const VkBuffer buffer = impl.BufferOf(to);
    if (present == nullptr || buffer == VK_NULL_HANDLE) {
        if (impl.failure.empty()) impl.failure = "CopyFromPresent: no present surface, or no range";
        return false;
    }
    const Bounds part = region.value_or(Bounds{0, 0, present->Width(), present->Height()});
    if (part.x < 0 || part.y < 0 || part.w <= 0 || part.h <= 0 || part.x + part.w > present->Width() || part.y + part.h > present->Height()) {
        if (impl.failure.empty()) impl.failure = "CopyFromPresent: the rectangle does not fit";
        return false;
    }
    StopEncoders();
    std::string error;
    if (!context_.StartCommandBuffer(&error)) {
        if (impl.failure.empty()) impl.failure = error;
        return false;
    }
    impl.Used(to);
    VkBufferImageCopy copy {};
    copy.bufferOffset = to.offset;
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageOffset = {part.x, part.y, 0};
    copy.imageExtent = {static_cast<std::uint32_t>(part.w), static_cast<std::uint32_t>(part.h), 1};
    vkCmdCopyImageToBuffer(impl.commands, present->Image(), VK_IMAGE_LAYOUT_GENERAL, buffer, 1, &copy);
    impl.FullBarrier();
    return true;
}

//@own: buffer and image copies Metal makes through blits of its own; they end the open pass (P5) and mark the target as a draw does
bool Frame::CopyToPresent(const BufferRange& from, int x, int y, int width, int height) {
    Context::Impl& impl = *context_.impl_;
    const VkBuffer buffer = impl.BufferOf(from);
    Platform::GpuSurface* present = impl.present;
    if (present == nullptr || buffer == VK_NULL_HANDLE || x < 0 || y < 0 || width <= 0 || height <= 0 ||
        x + width > present->Width() || y + height > present->Height() ||
        from.size < std::uint64_t {static_cast<std::uint32_t>(width)} * static_cast<std::uint32_t>(height) * (present->Format() == VK_FORMAT_R16G16B16A16_SFLOAT ? 8 : 4)) {
        if (impl.failure.empty()) impl.failure = "CopyToPresent: no present surface, or the rectangle does not fit";
        return false;
    }
    if (present->White() != 1.0 && present->Format() == VK_FORMAT_R16G16B16A16_SFLOAT) {
        constexpr std::uint32_t kDispatchPixels = 64u * 65535u;
        const std::uint32_t pixels = static_cast<std::uint32_t>(width) * static_cast<std::uint32_t>(height);
        for (std::uint32_t first = 0; first < pixels; first += kDispatchPixels) {
            const struct {
                std::uint32_t first, count;
                float white;
            } constants {first, pixels, static_cast<float>(present->White())};
            const std::uint32_t count = std::min(kDispatchPixels, pixels - first);
            if (!Dispatch(*KernelRegistry::Find("PresentWhite"), {&from, 1}, std::as_bytes(std::span {&constants, 1}), (count + 63) / 64, 1)) return false;
        }
    }
    StopEncoders();
    std::string error;
    if (!context_.StartCommandBuffer(&error)) {
        if (impl.failure.empty()) impl.failure = error;
        return false;
    }
    impl.Used(from);
    VkBufferImageCopy copy {};
    copy.bufferOffset = from.offset;
    copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    copy.imageOffset = {x, y, 0};
    copy.imageExtent = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1};
    vkCmdCopyBufferToImage(impl.commands, buffer, present->Image(), VK_IMAGE_LAYOUT_GENERAL, 1, &copy);
    impl.Barrier();
    return true;
}

//@own: Metal's memoryless attachment as a surface bound as the second colour attachment of the passes begun next (C3, P6)
void Frame::SetBorrowed(Surface* attachment) {
    borrowed_ = attachment;
}

//@own: the surfaces below the current one on the target stack, nearest first (each surface's +8 parent)
std::vector<Surface*> Frame::ParentSurfaces() const {
    std::vector<Surface*> out;
    for (auto it = below_.rbegin(); it != below_.rend(); ++it)
        if (*it != nullptr) out.push_back(*it);
    return out;
}

//@own: accessors
Material::Filter::DrawState& Frame::State() {
    return draw_state;
}

//@own: accessors
float (&Frame::FunctionArguments())[5][20] {
    return functionArgs_;
}

//@own: accessors
float (&Frame::CoordFunctionArguments())[4] {
    return coordFunctionArgs_;
}

//@own: the stores that start a draw array afresh (as the pyramid's passes ask)
void Frame::ArrayStart() {
    array.vertex_count = 0;
    array.index_cursor = array.index_storage;
    array.index_count = 0;
    array.index_capacity = F::ArrayState::kIndexCapacityAfterFlush;
}

//@own: the start of a pass, flushed first when the array cannot hold a quad (VariableBlurSurface.cpp's array_start_checked)
void Frame::ArrayStartChecked() {
    ArrayStart();
    if (array.vertex_capacity <= 3) {
        array.dirty = static_cast<std::uint16_t>(array.dirty | F::ArrayState::kFlushed);
        array_flush();
        ArrayStart();
    }
}

//@own: the state a call may change, copied
Frame::Snapshot Frame::Save() const {
    Snapshot saved;
    saved.drawState = draw_state;
    saved.backgroundUniforms = glass_background_uniforms;
    saved.foregroundUniforms = glass_foreground_uniforms;
    saved.sdfUniforms = sdf_fragment_uniforms;
    saved.gstate = gstate;
    saved.renderTarget = render_target;
    saved.scissor = scissor;
    saved.scissorEnabled = scissor_enabled;
    saved.array = array;
    std::memcpy(saved.functionArgs, functionArgs_, sizeof functionArgs_);
    std::memcpy(saved.coordFunctionArgs, coordFunctionArgs_, sizeof coordFunctionArgs_);
    saved.units[0] = units_[0];
    saved.units[1] = units_[1];
    saved.below = below_;
    saved.current = current_;
    saved.dataBuffer = dataBuffer_;
    saved.borrowed = borrowed_;
    return saved;
}

//@own: the state put back as saved, the open pass ended and the frame noted as lost: EndFrame drops its commands
void Frame::Restore(const Snapshot& saved) {
    StopEncoders();
    draw_state = saved.drawState;
    glass_background_uniforms = saved.backgroundUniforms;
    glass_foreground_uniforms = saved.foregroundUniforms;
    sdf_fragment_uniforms = saved.sdfUniforms;
    gstate = saved.gstate;
    render_target = saved.renderTarget;
    scissor = saved.scissor;
    scissor_enabled = saved.scissorEnabled;
    array = saved.array;
    std::memcpy(functionArgs_, saved.functionArgs, sizeof functionArgs_);
    std::memcpy(coordFunctionArgs_, saved.coordFunctionArgs, sizeof coordFunctionArgs_);
    units_[0] = saved.units[0];
    units_[1] = saved.units[1];
    if (current_ != nullptr) current_->state &= ~0x3Eu;
    for (Surface* surface : below_)
        if (surface != nullptr) surface->state &= ~0x3Eu;
    below_ = saved.below;
    current_ = saved.current;
    dataBuffer_ = saved.dataBuffer;
    borrowed_ = saved.borrowed;
    attached_ = nullptr;
    passBorrowed_ = nullptr;
    Context::Impl& impl = *context_.impl_;
    if (impl.failure.empty()) impl.failure = "a call inside the frame was left by an exception";
}

//@own: the frame's state kept as the call finds it
Frame::Guard::Guard(Frame& frame)
    : frame_(frame), saved_(std::make_unique<Snapshot>(frame.Save())), exceptions_(std::uncaught_exceptions()) {}

//@own: the state put back, and the frame noted as lost, when the call is left by an exception
Frame::Guard::~Guard() {
    if (std::uncaught_exceptions() > exceptions_) frame_.Restore(*saved_);
}

//@own: a data buffer is a staging carve of the frame; null when the pool cannot make one
F::Buffer* Frame::create_buffer(unsigned size, unsigned alignment) {
    const std::optional<BufferRange> range = Allocate(Arena::Staging, size, std::max(1u, alignment));
    if (!range) return nullptr;
    const std::span<std::byte> bytes = Bytes(*range);
    std::memset(bytes.data(), 0, bytes.size());
    DataBuffer& record = buffers_.emplace_back();
    record.buffer.data = bytes.data();
    record.range = *range;
    return &record.buffer;
}

//@own: the pool is host-coherent: the bytes are the GPU's as they are written
void Frame::finalize_buffer(F::Buffer* buffer) {
    (void)buffer;
}

//@own: the data buffer the next draws bind at fragment buffer(9) (encode_fragment_data)
void Frame::set_data_buffer(F::Buffer* buffer) {
    dataBuffer_ = nullptr;
    for (const DataBuffer& record : buffers_)
        if (&record.buffer == buffer) dataBuffer_ = &record;
}

//@re D QuartzCore __ZN2CA3OGL7Context12bind_surfaceEPNS0_7SurfaceEijNS0_13TextureFilterES4_f
void Frame::bind_surface(F::Surface* surface, int unit, unsigned a4, F::TextureFilter filter, float a6) {
    if (surface == nullptr || unit < 0 || unit > 1) return;
    Unit& u = units_[unit];
    u.surface = static_cast<Surface*>(surface);
    // The filters and the level go to the backend's bind (vtable +880, bind_surface_impl), whose sampler BoundSamplerOf
    // names; the state's +17 + unit takes the surface's image function (+153 & 0x3F), 0 for every surface here
    // (FilterSourceImageFunction).
    u.minification = a4;
    u.magnification = filter;
    if (unit == 0) draw_state.vertex_shader = Material::SdfEffect::FilterSourceImageFunction(false);
    // The texture matrix at draw state +0x60 + 16 * unit: (1 / width, 1 / height, 0, 0) for a surface with flag 0x10000000,
    // which every surface create_surface makes has. The last argument goes to the backend's bind (vtable +0x370, unread);
    // it is kept as the unit's lod bias, which the copy reads.
    u.textureMatrix[0] = 1.0f / static_cast<float>(surface->width);
    u.textureMatrix[1] = 1.0f / static_cast<float>(surface->height);
    u.textureMatrix[2] = 0.0f;
    u.textureMatrix[3] = 0.0f;
    u.lodBias = a6;
    if (unit == 0) std::memcpy(draw_state.state_60, u.textureMatrix, sizeof u.textureMatrix);
}

//@re D QuartzCore __ZN2CA3OGL7Context14unbind_surfaceEPNS0_7SurfaceEij
void Frame::unbind_surface(F::Surface* surface, int unit) {
    if (unit < 0 || unit > 1) return;
    if (surface != nullptr) {
        Surface* bound = static_cast<Surface*>(surface);
        // unbind_surface_impl: +272 takes the render encoders started (Context+3896); a surface with +156 bit 1 clears state
        // +497 bit 1.
        bound->unbindStamp = context_.impl_->encoders;
        if ((bound->marks & 0x2u) != 0) draw_state.blend_flags = static_cast<std::uint8_t>(draw_state.blend_flags & ~0x2u);
    }
    if (units_[unit].surface == surface) units_[unit].surface = nullptr;
}

//@re D QuartzCore __ZN2CA3OGL7Context10array_rectEffff
void Frame::array_rect(float x0, float y0, float x1, float y1) {
    F::Vertex* v = array.vertices + array.vertex_count;
    const std::size_t base = array.vertex_count;
    array.vertex_count += 4;
    v[0].x = x0, v[0].y = y0, v[0].z = 0.0f, v[0].w = 1.0f;
    v[1].x = x1, v[1].y = y0, v[1].z = 0.0f, v[1].w = 1.0f;
    v[2].x = x1, v[2].y = y1, v[2].z = 0.0f, v[2].w = 1.0f;
    v[3].x = x0, v[3].y = y1, v[3].z = 0.0f, v[3].w = 1.0f;
    // An indexed array takes the quad's indices (Context::array_indices, unread: here the quad's four vertices through
    // array_indices_vec).
    if (array.indexed != 0) {
        const std::uint16_t quad[4] = {static_cast<std::uint16_t>(base), static_cast<std::uint16_t>(base + 1),
                                       static_cast<std::uint16_t>(base + 2), static_cast<std::uint16_t>(base + 3)};
        array_indices_vec(quad);
    }
}

//@re D QuartzCore __ZN2CA3OGL7Context11array_flushEv
void Frame::array_flush() {
    if (contour_rect) {
        // map_ (0x18e01d2fc): u = (x - origin x) / width, v = (y - origin y) / height, v = 1 - v with the flip byte +232. A CA
        // layer's y runs up where Glassier's runs down: the flipped form is the unflipped v of Apple's space.
        const auto& r = *contour_rect;
        for (std::size_t i = 0; i < array.vertex_count; ++i) {
            F::Vertex& v = array.vertices[i];
            v.s1 = static_cast<float>((v.x - r[0]) / r[2]);
            v.t1 = static_cast<float>(1.0 - (v.y - r[1]) / r[3]);
        }
    }
    if (array.index_count != 0) {
        Draw(static_cast<const std::uint16_t*>(array.index_cursor), static_cast<std::uint32_t>(array.index_count));
        return;
    }
    if (array.vertex_count != 0) {
        // draw_elements of a non-indexed array (its quad primitive, unread): each four vertices as two triangles.
        std::vector<std::uint16_t> quads;
        for (std::size_t q = 0; q + 3 < array.vertex_count; q += 4)
            for (const std::size_t k : {0u, 1u, 2u, 2u, 3u, 0u}) quads.push_back(static_cast<std::uint16_t>(q + k));
        Draw(quads.data(), static_cast<std::uint32_t>(quads.size()));
    }
}

//@own: QuartzCore's ClippedArray::start (ClippedArray.h) on this context
void Frame::clipped_array_start(F::ClippedArray& clipped) {
    F::context_clipped_array_start(*this, clipped);
}

//@own: QuartzCore's ClippedArray::next_rect (ClippedArray.h) on this context
bool Frame::clipped_array_next_rect(F::ClippedArray& clipped, F::Bounds& rect) {
    return F::context_clipped_array_next_rect(*this, clipped, rect);
}

//@own: QuartzCore's Context::set_gstate (ClippedArray.h) on this context
F::Gstate* Frame::set_gstate(F::Gstate* state) {
    return F::context_set_gstate(*this, state);
}

//@own: a surface given back leaves the frame: its units emptied, so no later draw samples it, and its pass ended, so the same surface taken again from the recycle list is attached anew (its clear is not skipped as set_surface's same-attachment case)
void Frame::ForgetSurface(const Surface* surface) {
    for (Unit& unit : units_)
        if (unit.surface == surface) unit = Unit {};
    if (attached_ == surface) {
        StopEncoders();
        attached_ = nullptr;
        attachedLevel_ = 0;
    }
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext15bind_image_implEjPNS_6Render7TextureEjNS0_13TextureFilterES5_fNS0_15TextureEdgeModeEPfPKc
void Frame::BindTexture(Texture* texture, int unit, unsigned minification, unsigned magnification, float lodBias) {
    if (unit < 0 || unit > 1) return;
    // The trilinear filter before the first upload asks update_image for mip levels (CG §Mip levels): the record is made with them.
    if (minification == 2 && texture != nullptr && !texture->uploaded) texture->mipmapped = true;
    Unit& u = units_[unit];
    u = Unit {};
    if (texture == nullptr || texture->record == nullptr) return;
    u.surface = &texture->record->surface;
    // The trilinear filter (2) stays 2 only for a mipmapped record, else 1; the mag filter as given; the lod bias.
    u.mipmapped = texture->record->surface.levels > 1;
    u.minification = minification == 2 && !u.mipmapped ? 1 : minification;
    u.magnification = magnification;
    u.lodBias = lodBias;
    // Context::bind_image: the texture matrix (1, 1, 0, 0), for a record without bits 56 and 59 (normalized coordinates).
    u.textureMatrix[0] = 1.0f, u.textureMatrix[1] = 1.0f, u.textureMatrix[2] = 0.0f, u.textureMatrix[3] = 0.0f;
    if (unit == 0) std::memcpy(draw_state.state_60, u.textureMatrix, sizeof u.textureMatrix);
}

//@own: the bytes of one draw argument carved from the staging arena
std::optional<BufferRange> Frame::Put(const void* bytes, std::size_t size, std::size_t alignment) {
    Context::Impl& impl = *context_.impl_;
    const std::optional<BufferRange> range = Allocate(Arena::Staging, size, alignment);
    if (!range) {
        if (impl.failure.empty()) impl.failure = "the buffer pool could not make a buffer";
        return std::nullopt;
    }
    std::memcpy(Bytes(*range).data(), bytes, size);
    return range;
}

//@re D QuartzCore __ZN2CA3OGL7Context18marked_destinationEv
void Frame::MarkedDestination() {
    if (current_ != nullptr) MarkSurface(current_);
}

//@own: what bind_square, bind_circle and bind_supercircle share (UF §Rounded rectangles and borders)
void Frame::BindCoverage(unsigned unit, std::uint8_t imageFunction, const float* parameters, float range[2]) {
    if (unit > 1) throw std::logic_error("a coverage function bound past unit 1");
    (unit == 0 ? draw_state.vertex_shader : draw_state.byte_12) = imageFunction;
    float* matrix = units_[unit].textureMatrix;
    matrix[0] = 1.0f, matrix[1] = 1.0f, matrix[2] = 0.0f, matrix[3] = 0.0f;   // xmmword_18E117FF0
    float* args = draw_state.image_args[unit];
    if (parameters != nullptr) args[0] = parameters[0], args[1] = parameters[1], args[2] = parameters[0], args[3] = parameters[1];
    else args[0] = args[1] = args[2] = args[3] = 0.0f;
    range[0] = -1.0f, range[1] = 1.0f;   // FMOV V0.2S, #-1.0; FNEG D0
}

//@re D QuartzCore __ZN2CA3OGL7Context11bind_squareEjbbPf
void Frame::BindSquare(unsigned unit, float range[2]) {
    BindCoverage(unit, 9, nullptr, range);
}

//@re D QuartzCore __ZN2CA3OGL7Context11bind_circleEjibbPf
void Frame::BindCircle(unsigned unit, int, float range[2]) {
    BindCoverage(unit, 10, nullptr, range);
}

//@re D QuartzCore __ZN2CA3OGL7Context16bind_supercircleEjibbPfjS2_
void Frame::BindSupercircle(unsigned unit, int, float range[2], unsigned curve, const float* parameters) {
    // byte_18E118C24: the image function of each curve.
    constexpr std::uint8_t kFunctionOfCurve[4] = {10, 11, 12, 13};
    if (curve > 3) throw std::logic_error("bind_supercircle: curve " + std::to_string(curve));
    BindCoverage(unit, kFunctionOfCurve[curve], parameters, range);
}

// Unit 0 by rr_gaussian_image, its seven numbers at state+0x190, nothing bound.
//@re D QuartzCore __ZN2CA3OGL22emit_shadow_round_rectERNS0_7ContextERNS_4RectERKNS_4Vec2IfEEddNS0_13ExtendedColorEibbjjRKNS_9TransformEf
void Frame::BindRoundedGaussian(const std::array<float, 7>& numbers) {
    float range[2];
    BindCoverage(0, 14, nullptr, range);
    std::copy(numbers.begin(), numbers.end(), draw_state.image_args[0]);
}

//@own: a 1 x 1 texture of zero texels the uber function's unbound units sample (a Vulkan descriptor must be valid where the module uses it; Metal binds none)
bool Frame::MakeBlank() {
    std::string error;
    Texture* blank = context_.CreateTexture({1, 1, PixelFormat::Bgra8Unorm, 1}, &error);
    const std::byte zero[4] {};
    if (blank == nullptr || !context_.UpdateTexture(blank, zero, 1, &error)) {
        if (context_.impl_->failure.empty()) context_.impl_->failure = "the blank texture: " + error;
        return false;
    }
    blank_ = blank;
    return true;
}

//@own: MetalContext::draw over Vulkan (D8): attach, the Spec, its pipeline, scissor, a descriptor set of the kernel's bindings, the carves, the indexed draw, marked_destination
void Frame::Draw(const std::uint16_t* indices, std::uint32_t indexCount) {
    Context::Impl& impl = *context_.impl_;
    if (indexCount == 0 || !impl.failure.empty()) return;
    const std::uint8_t function = draw_state.fragment_shader;
    // An SDF element (LayerNode::apply): texture function 1 over the analytic field emit_sdf_bounds selected at +0x11.
    const bool sdfElement = function == kTextureFunctionCopy && ((draw_state.vertex_shader >= 20 && draw_state.vertex_shader <= 22) || draw_state.vertex_shader == 46);
    const bool sdfEffectFunction = function == 67 || function == 68 || function == Material::Tint::kSdfFillTextureFunction ||
                                   function == Material::Tint::kSdfGradientTextureFunction || function == Material::Tint::kSdfContourTextureFunction ||
                                   (function >= Material::SdfEffect::kSdfShadowTextureFunction && function <= Material::SdfEffect::kSdfGlassHighlightTextureFunction);
    const bool sdfEffect = sdfEffectFunction || sdfElement;
    const std::uint8_t imageFunction = sdfEffect ? draw_state.vertex_shader : 0;
    // The layer graph's draws: the uber function with +0x11 and +0x12 as the units' image functions. Texture function 0, the colour
    // alone, is the uber's whoever draws it (emit_quad_surround around an SDF element's one quad).
    const bool uberFixed = draw_state.uber_fixed || function == 0;
    std::uint8_t uberImages = 0;
    std::optional<KernelId> id;
    if (uberFixed) {
        uberImages = UberFixedImageCount(function, draw_state.vertex_shader, draw_state.byte_12);
        id = KernelRegistry::Find("uber_fixed");
    } else {
        id = KernelRegistry::Find(function, imageFunction);
    }
    if (!id) {
        impl.failure = "texture function " + std::to_string(function) + " is not drawn by this backend";
        return;
    }
    if (current_ == nullptr) {
        impl.failure = "a draw with no target";
        return;
    }
    if (current_ != attached_ || LevelOf(*current_) != attachedLevel_) PrepareDestination(0);
    PipelineSpec spec =
        PipelineSpecOf(*id, attached_->format, draw_state.blend, (draw_state.blend_flags & 1) != 0, borrowed_ != nullptr ? 2 : 1);
    // A kernel that is not an uber function blends only in the pipeline: lift_blend_function must leave its fragment 63
    // (blend 1, or 3 under +497, lifted whole).
    if (!uberFixed && !sdfEffect && spec.fragmentBlend != 63) {
        impl.failure = "blend " + std::to_string(draw_state.blend) + " is not read";
        return;
    }
    // The gradient through any blend but 42 reads the destination alone.
    if (function == 61 && spec.fragmentBlend != Material::Tint::kBackdropAwareVibrantBlend) {
        id = KernelRegistry::Find(function, imageFunction, 43);
        spec.kernel = id.value();
    }
    if (uberFixed) {
        UberFixedCheckBlend(spec.fragmentBlend);
        if (spec.fragmentBlend == Material::Tint::kBackdropAwareVibrantBlend) {
            id = KernelRegistry::Find("uber_fixed_backdrop");
            spec.kernel = *id;
        } else if (UberFixedReadsDestination(function, spec.fragmentBlend, uberImages >= 1 ? draw_state.vertex_shader : 0,
                                             uberImages == 2 ? draw_state.byte_12 : 0)) {
            id = KernelRegistry::Find("uber_fixed_dest");
            spec.kernel = *id;
        }
        spec.uberTexture = function;
        spec.uberImages = uberImages;
        spec.uberImage0 = uberImages >= 1 ? draw_state.vertex_shader : 0;
        spec.uberImage1 = uberImages == 2 ? draw_state.byte_12 : 0;
        // An image function other than the sample binds no image: its unit takes the blank texture (made before the pass).
        if (blank_ == nullptr && !MakeBlank()) return;
    }
    const Kernel& kernel = KernelRegistry::Of(*id);
    const std::uint8_t fragmentBlend =
        kernel.specialization == KernelSpecialization::Uber || uberFixed ? spec.fragmentBlend : 0;
    // Blend 42 reads the borrowed attachment, which the pass must bind; a pass that binds it takes only blend 42's draws.
    if ((fragmentBlend == Material::Tint::kBackdropAwareVibrantBlend) != (borrowed_ != nullptr)) {
        impl.failure = borrowed_ == nullptr ? "blend 42 drawn with no borrowed attachment"
                                            : "a draw other than blend 42's in a pass with a borrowed attachment";
        return;
    }
    // A pass binds the borrowed attachment it began with: another ends it, and the draw begins the next.
    if (rendering_ && passBorrowed_ != borrowed_) StopEncoders();
    if (!StartRenderEncoder()) return;
    Surface& target = *attached_;
    const std::uint32_t level = attachedLevel_;
    std::string error;
    const VkPipeline pipeline = impl.PipelineOf(spec, &error);
    if (pipeline == VK_NULL_HANDLE) {
        if (impl.failure.empty()) impl.failure = error;
        return;
    }
    const PipelineLayout* layout = impl.LayoutOf(kernel.bindings);
    if (layout == nullptr) return;

    // The vertices and the indices.
    const std::size_t vertexCount = std::max<std::size_t>(array.vertex_count, 1);
    const std::optional<BufferRange> vertexAt = Put(array.vertices, vertexCount * sizeof(F::Vertex), 16);
    const std::optional<BufferRange> indexAt = Put(indices, indexCount * sizeof(std::uint16_t), 4);
    if (!vertexAt || !indexAt) return;

    // The arguments.
    float mvp[16];
    ProjectionOf(target, mvp);
    alignas(16) std::uint8_t uniforms[400] {};
    std::size_t uniformSize = 0;
    if (uberFixed) {
        // CA::OGL::Metal::Uniform (272 bytes): encode_uniform_image_arg's flag 0x10 (image functions 11..13) copies each
        // unit's coverage parameters to image_arg[3 unit]; texture functions 1..15 write no union.
        for (int unit = 0; unit < uberImages; ++unit) {
            const std::uint8_t f = unit == 0 ? draw_state.vertex_shader : draw_state.byte_12;
            if (f >= 11 && f <= 13) std::memcpy(uniforms + 48 * unit, draw_state.image_args[unit], 16);
            if (f == 14) std::memcpy(uniforms + 48 * unit, draw_state.image_args[unit], 28);   // flag 0x40
        }
        if (fragmentBlend == Material::Tint::kBackdropAwareVibrantBlend || fragmentBlend == 43) {
            // encode_uniform_blend_arg at the Uniform's +96 (the record set_gstate left at +0x118), as the SDF effects' draws.
            std::array<float, 24> record {};
            if (draw_state.blend_record != nullptr) std::copy_n(draw_state.blend_record, record.size(), record.begin());
            std::array<float, 8> state {};
            std::copy_n(draw_state.blend_state, state.size(), state.begin());
            std::uint8_t* at = uniforms + 96;
            bool changed = false;
            Material::SdfEffect::EncodeUniformBlendArg(fragmentBlend, record, at, changed, state);
        }
        // encode_uniform_function_args (0x18df608c4): the colour matrices' halves from the argument slots into the union
        // at +208 (texture_function_info's byte 1, 0x9c or 0xac).
        if ((function >= 18 && function <= 25) || function == 53) {
            std::array<float, 60> arguments {};
            std::memcpy(arguments.data(), functionArgs_, sizeof(float) * arguments.size());
            std::uint8_t* at = uniforms + 208;
            bool changed = false;
            Material::SdfEffect::EncodeUniformFunctionArgs(arguments, function, at, changed);
        }
        uniformSize = 272;
    } else if (sdfEffect) {
        // CA::OGL::Metal::Uniform (272 bytes): the images' arguments at 0 (encode_uniform_image_arg), the blend's at 96
        // (encode_uniform_blend_arg, the record set_gstate left at +0x118), the function's union at 208
        // (encode_uniform_function_args from Context+176), the offsets of the struct fixed_frag_lph_cph reads.
        std::uint8_t images[96];
        if (!EncodeUniformImageArg(imageFunction, draw_state.sdf_uniforms, images)) {
            impl.failure = "image function " + std::to_string(imageFunction) + " of an SDF effect is not drawn by this backend";
            return;
        }
        std::memcpy(uniforms, images, sizeof images);
        std::array<float, 24> record {};
        if (draw_state.blend_record != nullptr) std::copy_n(draw_state.blend_record, record.size(), record.begin());
        std::array<float, 8> state {};
        std::copy_n(draw_state.blend_state, state.size(), state.begin());
        std::uint8_t* at = uniforms + 96;
        bool changed = false;
        Material::SdfEffect::EncodeUniformBlendArg(fragmentBlend, record, at, changed, state);
        // Texture function 1 has no flags in texture_function_info: encode_uniform_function_args writes nothing.
        if (!sdfElement) {
            std::array<float, 60> arguments {};
            std::memcpy(arguments.data(), functionArgs_, sizeof(float) * arguments.size());
            at = uniforms + 208;
            Material::SdfEffect::EncodeUniformFunctionArgs(arguments, function, at, changed);
        }
        uniformSize = 272;
    } else if (function == kTextureFunctionCopy) {
        // CA::OGL::Metal::Uniform (272 bytes); the copy reads its field 8 (offset 192), the coordinate function's arguments.
        // encode_uniform_image_arg, which writes it, is unread; only that field is written here.
        std::memcpy(uniforms + 192, coordFunctionArgs_, sizeof coordFunctionArgs_);
        uniformSize = 272;
    } else {
        // The argument slots: Context+0xB0 + 80 * i. A field kernel's first slot is the field's uniforms and the glass
        // uniforms start at the second (+0x100); the pyramid's kernels read function_args.
        alignas(16) std::uint8_t slots[400] {};
        if (function == kTextureFunctionVariableBlurDownsample || function == kTextureFunctionVariableBlurClampDownsample ||
            function == kTextureFunctionVariableBlur || IsGaussianBlurFunction(function)) {
            std::memcpy(slots, functionArgs_, sizeof functionArgs_);
        } else if (function >= F::kShaderGlassBackgroundSdf && function < F::kShaderGlassBackgroundSdf + 8) {
            std::memcpy(slots, &sdf_fragment_uniforms, sizeof sdf_fragment_uniforms);
            std::memcpy(slots + 80, &glass_background_uniforms, sizeof glass_background_uniforms);
        } else if (function == F::kShaderGlassForegroundSdf) {
            std::memcpy(slots, &sdf_fragment_uniforms, sizeof sdf_fragment_uniforms);
            std::memcpy(slots + 80, &glass_foreground_uniforms, sizeof glass_foreground_uniforms);
        } else if (function >= F::kShaderGlassBackground && function < F::kShaderGlassBackground + 8) {
            // A texture kernel has no field slot: its glass uniforms start at the first (texture_function_info's
            // descriptors for 70..77 begin with 0x2C, the field kernels' with 0x1C).
            std::memcpy(slots, &glass_background_uniforms, sizeof glass_background_uniforms);
        } else if (function == F::kShaderGlassForeground) {
            std::memcpy(slots, &glass_foreground_uniforms, sizeof glass_foreground_uniforms);
        }
        uniformSize = EncodeUniformFunctionArgs(kernel, slots, uniforms);
    }
    // encode_edr_resolve: half(pow(target scale * 1, 1 / gamma)); the draw state's own factor (+0x148, when bit 0 of +0x141 is
    // set) is not kept by GlassDrawContext and is taken as absent.
    const std::uint16_t edr = HalfOf(std::pow(target.scale * 1.0f, 1.0f / gamma));
    const float lodBias = units_[0].lodBias;
    // Unit 0's texture matrix, the draw state's +0x60 (bind_surface's, or emit_sdf_bounds_internal's (1, 1, 0, 0) for a
    // field drawn with no surface).
    const float* textureMatrix = sdfEffect ? draw_state.state_60 : units_[0].textureMatrix;

    std::vector<VkWriteDescriptorSet> writes;
    std::vector<VkDescriptorBufferInfo> buffers;
    std::vector<VkDescriptorImageInfo> images;
    buffers.reserve(kernel.bindings.size());
    images.reserve(kernel.bindings.size());
    Surface* source = units_[0].surface;
    SurfaceRecord& targetRecord = *impl.recordOf.at(&target);
    for (const KernelBinding& binding : kernel.bindings) {
        VkWriteDescriptorSet write = Zeroed<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET);
        write.dstBinding = binding.binding;
        write.descriptorCount = 1;
        std::optional<BufferRange> at;
        switch (binding.resource) {
        case BindingResource::MvpMatrix: at = Put(mvp, sizeof mvp, 16); break;
        case BindingResource::TextureMatrix: at = Put(textureMatrix, 16, 16); break;
        case BindingResource::TextureMatrices: {
            float both[8];
            std::memcpy(both, units_[0].textureMatrix, 16);
            std::memcpy(both + 4, units_[1].textureMatrix, 16);
            at = Put(both, sizeof both, 16);
            break;
        }
        case BindingResource::Uniforms: at = Put(uniforms, std::max<std::size_t>(uniformSize, 16), 16); break;
        case BindingResource::LodBias: at = Put(&lodBias, 4, 4); break;
        case BindingResource::EdrScale: at = Put(&edr, 2, 4); break;
        case BindingResource::DataBuffer:
            if (dataBuffer_ == nullptr) {
                const std::uint32_t none = 0;   // encode_fragment_data with no buffer: four bytes at buffer(9)
                at = Put(&none, 4, 4);
            } else {
                at = dataBuffer_->range;
            }
            break;
        case BindingResource::Texture:
        case BindingResource::SeparateTexture:
        case BindingResource::SeparateTexture1:
        case BindingResource::Sampler:
        case BindingResource::Sampler1:
        case BindingResource::FieldTexture:
        case BindingResource::ColorMap:
        case BindingResource::Destination:
        case BindingResource::Backdrop:
        case BindingResource::Storage: break;
        }
        if (binding.kind == BindingKind::InputAttachment) {
            // The target's attachment read in place (dynamic rendering local read): Metal's framebuffer fetch; the borrowed
            // attachment is the pass's second.
            const VkImageView view = binding.resource == BindingResource::Backdrop ? impl.recordOf.at(borrowed_)->attachments[0]
                                                                                   : targetRecord.attachments[level];
            images.push_back({VK_NULL_HANDLE, view, VK_IMAGE_LAYOUT_GENERAL});
            write.descriptorType = VK_DESCRIPTOR_TYPE_INPUT_ATTACHMENT;
            write.pImageInfo = &images.back();
        } else if (binding.kind == BindingKind::StorageBuffer) {
            if (!at) return;
            buffers.push_back({impl.BufferOf(*at), at->offset, at->size});
            write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            write.pBufferInfo = &buffers.back();
        } else {
            VkImageView view = VK_NULL_HANDLE;
            if (binding.kind != BindingKind::Sampler) {
                const bool unit1 = binding.resource == BindingResource::FieldTexture || binding.resource == BindingResource::ColorMap ||
                                   binding.resource == BindingResource::SeparateTexture1;
                Surface* bound = unit1 ? units_[1].surface : source;
                if (uberFixed && (bound == nullptr || !UberFixedSamples(unit1 ? draw_state.byte_12 : draw_state.vertex_shader) ||
                                  uberImages < (unit1 ? 2 : 1)))
                    bound = &blank_->record->surface;
                if (bound == nullptr) {
                    impl.failure = "texture function " + std::to_string(function) + " drawn with no surface at unit " +
                                   (unit1 ? "1" : "0");
                    return;
                }
                SurfaceRecord& record = *impl.recordOf.at(bound);
                impl.Used(record);
                view = bound == &target ? impl.Above(record, level) : SampledView(impl, *bound, record);
                if (view == VK_NULL_HANDLE) return;
            }
            // An SDF effect samples its field with the sampler bind_surface made for unit 0's filters; the other kernels
            // with the registry's.
            SamplerKind kind = kernel.sampler;
            if (binding.resource == BindingResource::ColorMap) {
                // sdf_gradient's constexpr sampler (__air_sampler_state.146): clamp to edge, linear, not mipmapped.
                kind = SamplerKind::ClampToEdgeNoMip;
            } else if (uberFixed) {
                // bind_surface_impl's sampler for the unit's filters; a unit with no image takes the copy's.
                const bool unit1 = binding.resource == BindingResource::Sampler1 || binding.resource == BindingResource::SeparateTexture1;
                const Unit& u = units_[unit1 ? 1 : 0];
                const std::uint8_t f = unit1 ? draw_state.byte_12 : draw_state.vertex_shader;
                if (u.surface != nullptr && UberFixedSamples(f) && uberImages >= (unit1 ? 2 : 1)) {
                    const std::optional<SamplerKind> bound = BoundSamplerOf(u.minification, u.magnification, u.lodBias, u.mipmapped);
                    if (!bound) {
                        impl.failure = "a surface bound with filters " + std::to_string(u.minification) + ", " +
                                       std::to_string(u.magnification) + " is not read";
                        return;
                    }
                    kind = *bound;
                }
            } else if (sdfEffectFunction) {
                const std::optional<SamplerKind> bound = BoundSamplerOf(units_[0].minification, units_[0].magnification, units_[0].lodBias, units_[0].mipmapped);
                if (!bound) {
                    impl.failure = "a field bound with filters " + std::to_string(units_[0].minification) + ", " +
                                   std::to_string(units_[0].magnification) + " is not read";
                    return;
                }
                kind = *bound;
            }
            images.push_back({impl.samplers[static_cast<int>(kind)], view, VK_IMAGE_LAYOUT_GENERAL});
            write.descriptorType = binding.kind == BindingKind::CombinedImageSampler ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER
                                   : binding.kind == BindingKind::SampledImage       ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE
                                                                                     : VK_DESCRIPTOR_TYPE_SAMPLER;
            write.pImageInfo = &images.back();
        }
        writes.push_back(write);
    }

    const VkCommandBuffer c = impl.commands;
    // Metal's framebuffer fetch reads what the draws before it in the pass wrote; a Vulkan input attachment read in a
    // dynamic-rendering pass sees an earlier draw's writes only through a by-region dependency between the two (Vulkan
    // 1.4's local read: a pipeline barrier inside the pass, framebuffer-space stages, VK_DEPENDENCY_BY_REGION_BIT).
    const bool readsAttachment = std::any_of(kernel.bindings.begin(), kernel.bindings.end(),
                                             [](const KernelBinding& b) { return b.kind == BindingKind::InputAttachment; });
    // The pass's first draw waits too: the clear its begin recorded is a write like a draw's, and a read that does not wait for it sees
    // what the surface held before (a tint's gradient blended over the group's last use).
    const bool waitsForAttachment = readsAttachment;
    if (waitsForAttachment) impl.LocalReadBarrier();
    const std::uint32_t levelWidth = std::max(1u, static_cast<std::uint32_t>(target.width) >> level);
    const std::uint32_t levelHeight = std::max(1u, static_cast<std::uint32_t>(target.height) >> level);
    const VkDescriptorSet set = impl.SetOf(layout->set);
    if (set == VK_NULL_HANDLE) return;
    for (VkWriteDescriptorSet& write : writes) write.dstSet = set;
    vkUpdateDescriptorSets(impl.device, static_cast<std::uint32_t>(writes.size()), writes.data(), 0, nullptr);
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, layout->layout, 0, 1, &set, 0, nullptr);
    const VkViewport viewport {0.0f, static_cast<float>(levelHeight), static_cast<float>(levelWidth),
                               -static_cast<float>(levelHeight), 0.0f, 1.0f};
    vkCmdSetViewport(c, 0, 1, &viewport);
    VkRect2D clipRect {{0, 0}, {levelWidth, levelHeight}};
    // Context+0x40: the draw is clipped to the scissor (Context+0x20, in the target's coordinates).
    if (scissor_enabled != 0 && level == 0) {
        const std::int64_t sx = scissor.x, sy = scissor.y;
        const std::int32_t x0 = static_cast<std::int32_t>(std::clamp<std::int64_t>(sx - target.origin_x, 0, levelWidth));
        const std::int32_t y0 = static_cast<std::int32_t>(std::clamp<std::int64_t>(sy - target.origin_y, 0, levelHeight));
        const std::int32_t x1 = static_cast<std::int32_t>(std::clamp<std::int64_t>(sx + scissor.w - target.origin_x, x0, levelWidth));
        const std::int32_t y1 = static_cast<std::int32_t>(std::clamp<std::int64_t>(sy + scissor.h - target.origin_y, y0, levelHeight));
        clipRect = {{x0, y0}, {static_cast<std::uint32_t>(x1 - x0), static_cast<std::uint32_t>(y1 - y0)}};
    }
    vkCmdSetScissor(c, 0, 1, &clipRect);
    const VkBuffer vertexBuffer = impl.BufferOf(*vertexAt);
    const VkDeviceSize vertexOffset = vertexAt->offset;
    vkCmdBindVertexBuffers(c, 0, 1, &vertexBuffer, &vertexOffset);
    vkCmdBindIndexBuffer(c, impl.BufferOf(*indexAt), indexAt->offset, VK_INDEX_TYPE_UINT16);
    if (readsAttachment) {
        // A triangle at a time, each after the one before it: along the edge two triangles of one draw share, the second's reads met blocks
        // of the target the first was writing and returned neither value (green specks on the diagonal of a wide highlight, on NVIDIA and AMD).
        for (std::uint32_t first = 0; first < indexCount; first += 3) {
            if (first > 0) impl.LocalReadBarrier();
            vkCmdDrawIndexed(c, std::min(3u, static_cast<std::uint32_t>(indexCount) - first), 1, first, 0, 0);
        }
    } else {
        vkCmdDrawIndexed(c, indexCount, 1, 0, 0, 0);
    }
    impl.pool->Mark();
    ++impl.statistics.draws;
    MarkedDestination();

    DrawRecord record;
    record.textureFunction = function;
    record.indexCount = indexCount;
    record.minX = record.minY = std::numeric_limits<float>::max();
    record.maxX = record.maxY = std::numeric_limits<float>::lowest();
    for (std::uint32_t i = 0; i < indexCount; ++i) {
        const F::Vertex& v = array.vertices[indices[i]];
        record.minX = std::min(record.minX, v.x), record.maxX = std::max(record.maxX, v.x);
        record.minY = std::min(record.minY, v.y), record.maxY = std::max(record.maxY, v.y);
    }
    record.vertices.assign(array.vertices, array.vertices + array.vertex_count);
    record.indices.assign(indices, indices + indexCount);
    record.uniforms.assign(uniforms, uniforms + uniformSize);
    if (dataBuffer_ != nullptr) {
        const std::span<std::byte> data = Bytes(dataBuffer_->range);
        const auto* first = reinterpret_cast<const std::uint8_t*>(data.data());
        record.data.assign(first, first + data.size());
    }
    record.edrScale = edr;
    record.surfaceX = target.origin_x;
    record.surfaceY = target.origin_y;
    record.surfaceWidth = target.width;
    record.surfaceHeight = target.height;
    record.level = level;
    record.levelWidth = levelWidth;
    record.levelHeight = levelHeight;
    std::memcpy(record.textureMatrix, textureMatrix, sizeof record.textureMatrix);
    record.pipelineFunction = spec.blendFunction;
    record.imageFunction = uberFixed ? spec.uberImage0 : imageFunction;
    record.fragmentBlend = fragmentBlend;
    record.scissored = scissor_enabled != 0;
    record.scissor = scissor;
    record.waitsForAttachment = waitsForAttachment;
    impl.draws.push_back(std::move(record));
}

} // namespace Glassier::Render
