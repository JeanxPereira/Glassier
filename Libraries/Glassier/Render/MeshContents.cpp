#include "ContextImpl.h"
#include <Glassier/Render/MeshContents.h>
#include <Glassier/Render/GpuDevice.h>

#include <algorithm>
#include <array>

namespace Glassier::Render {

namespace {

constexpr VkFormat kColor = VK_FORMAT_B8G8R8A8_UNORM, kLinearColor = VK_FORMAT_B8G8R8A8_SRGB, kDepth = VK_FORMAT_D32_SFLOAT;
constexpr VkSampleCountFlagBits kSamples = VK_SAMPLE_COUNT_4_BIT;

//@own: a Vulkan structure of nothing but its type
template <typename T>
T Zeroed(VkStructureType type) {
    T value {};
    value.sType = type;
    return value;
}

//@own: the program's pipeline, made the first time it draws and kept with the context
const MeshPipeline* PipelineOf(Context::Impl& impl, const MeshProgram& program) {
    if (const auto it = impl.meshPipelines.find(program.fragment.data()); it != impl.meshPipelines.end()) return &it->second;
    MeshPipeline made;
    std::vector<VkDescriptorSetLayoutBinding> bindings;
    for (std::uint32_t i = 0; i < program.buffers + program.textures; ++i) {
        const bool buffer = i < program.buffers;
        bindings.push_back({i, buffer ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1,
                            static_cast<VkShaderStageFlags>(buffer ? VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_FRAGMENT_BIT), nullptr});
    }
    VkDescriptorSetLayoutCreateInfo set = Zeroed<VkDescriptorSetLayoutCreateInfo>(VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO);
    set.bindingCount = static_cast<std::uint32_t>(bindings.size());
    set.pBindings = bindings.data();
    if (!impl.Fail(vkCreateDescriptorSetLayout(impl.device, &set, nullptr, &made.set), "vkCreateDescriptorSetLayout")) return nullptr;
    const VkPushConstantRange push {VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, program.constantBytes};
    VkPipelineLayoutCreateInfo layout = Zeroed<VkPipelineLayoutCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO);
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &made.set;
    layout.pushConstantRangeCount = program.constantBytes > 0 ? 1 : 0;
    layout.pPushConstantRanges = &push;
    const auto drop = [&]() -> const MeshPipeline* {
        if (made.layout != VK_NULL_HANDLE) vkDestroyPipelineLayout(impl.device, made.layout, nullptr);
        vkDestroyDescriptorSetLayout(impl.device, made.set, nullptr);
        return nullptr;
    };
    if (!impl.Fail(vkCreatePipelineLayout(impl.device, &layout, nullptr, &made.layout), "vkCreatePipelineLayout")) return drop();

    std::array<VkPipelineShaderStageCreateInfo, 2> stages;
    for (std::size_t i = 0; i < 2; ++i) {
        stages[i] = Zeroed<VkPipelineShaderStageCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO);
        stages[i].stage = i == 0 ? VK_SHADER_STAGE_VERTEX_BIT : VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[i].module = impl.Module(i == 0 ? program.vertex : program.fragment);
        stages[i].pName = "main";
        if (stages[i].module == VK_NULL_HANDLE) return drop();
    }
    const auto input = Zeroed<VkPipelineVertexInputStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO);
    auto assembly = Zeroed<VkPipelineInputAssemblyStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO);
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    auto viewport = Zeroed<VkPipelineViewportStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO);
    viewport.viewportCount = viewport.scissorCount = 1;
    auto raster = Zeroed<VkPipelineRasterizationStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO);
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_BACK_BIT;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;
    auto multisample = Zeroed<VkPipelineMultisampleStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO);
    multisample.rasterizationSamples = kSamples;
    auto depth = Zeroed<VkPipelineDepthStencilStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO);
    depth.depthTestEnable = depth.depthWriteEnable = VK_TRUE;
    depth.depthCompareOp = VK_COMPARE_OP_LESS;
    VkPipelineColorBlendAttachmentState attachment {};
    attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    auto blend = Zeroed<VkPipelineColorBlendStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO);
    blend.attachmentCount = 1;
    blend.pAttachments = &attachment;
    constexpr VkDynamicState kDynamic[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    auto dynamic = Zeroed<VkPipelineDynamicStateCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO);
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = kDynamic;
    auto rendering = Zeroed<VkPipelineRenderingCreateInfo>(VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO);
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = program.linear ? &kLinearColor : &kColor;
    rendering.depthAttachmentFormat = kDepth;
    auto info = Zeroed<VkGraphicsPipelineCreateInfo>(VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO);
    info.pNext = &rendering;
    info.stageCount = 2;
    info.pStages = stages.data();
    info.pVertexInputState = &input;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multisample;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blend;
    info.pDynamicState = &dynamic;
    info.layout = made.layout;
    if (!impl.Fail(vkCreateGraphicsPipelines(impl.device, impl.gpu->PipelineCache(), 1, &info, nullptr, &made.pipeline), "vkCreateGraphicsPipelines")) return drop();
    impl.gpu->RequestPipelineCacheSave();
    return &impl.meshPipelines.emplace(program.fragment.data(), made).first->second;
}

} // namespace

// The colour of four samples and the depth, neither kept after the pass.
struct MeshContents::Attachments {
    VkDevice device = VK_NULL_HANDLE;
    std::array<VkImage, 2> images {};
    std::array<VkDeviceMemory, 2> memory {};
    std::array<VkImageView, 2> views {};
    std::uint64_t lastOrdinal = 0;

    //@own: the images given back
    ~Attachments() {
        for (std::size_t i = 0; i < 2; ++i) {
            if (views[i] != VK_NULL_HANDLE) vkDestroyImageView(device, views[i], nullptr);
            if (images[i] != VK_NULL_HANDLE) vkDestroyImage(device, images[i], nullptr);
            if (memory[i] != VK_NULL_HANDLE) vkFreeMemory(device, memory[i], nullptr);
        }
    }
};

//@own: over a context
MeshContents::MeshContents(Context& context) : context_(context) {}

//@own: the texture given back, and the attachments once the last pass over them completed
MeshContents::~MeshContents() {
    if (texture_ != nullptr) context_.ReleaseTexture(texture_);
    RetireAttachments();
    if (!retired_.empty()) context_.Wait(nullptr);
}

//@own: a hand over `context`
std::unique_ptr<MeshContents> MeshContents::Create(Context& context) {
    return std::unique_ptr<MeshContents>(new MeshContents(context));
}

//@own: the attachments put aside, and those put aside before let go when nothing draws into them any more
void MeshContents::RetireAttachments() {
    if (attachments_) retired_.push_back(std::move(attachments_));
    const std::uint64_t completed = context_.impl_->Completed();
    std::erase_if(retired_, [&](const std::unique_ptr<Attachments>& a) { return a->lastOrdinal <= completed; });
}

//@own: the two images at the pass's size
bool MeshContents::MakeAttachments(int width, int height, bool linear, std::string* error) {
    Context::Impl& impl = *context_.impl_;
    RetireAttachments();
    auto made = std::make_unique<Attachments>();
    made->device = impl.device;
    for (std::size_t i = 0; i < 2; ++i) {
        VkImageCreateInfo info = Zeroed<VkImageCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO);
        info.imageType = VK_IMAGE_TYPE_2D;
        info.format = i == 1 ? kDepth : linear ? kLinearColor : kColor;
        info.extent = {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height), 1};
        info.mipLevels = info.arrayLayers = 1;
        info.samples = kSamples;
        info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = static_cast<VkImageUsageFlags>(i == 0 ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT) | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
        if (!impl.Check(vkCreateImage(impl.device, &info, nullptr, &made->images[i]), "vkCreateImage", error)) return false;
        VkMemoryRequirements requirements;
        vkGetImageMemoryRequirements(impl.device, made->images[i], &requirements);
        VkMemoryAllocateInfo allocate = Zeroed<VkMemoryAllocateInfo>(VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO);
        allocate.allocationSize = requirements.size;
        allocate.memoryTypeIndex = impl.gpu->MemoryType(requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, false);
        if (!impl.Check(vkAllocateMemory(impl.device, &allocate, nullptr, &made->memory[i]), "vkAllocateMemory", error)) return false;
        ++impl.statistics.memoryAllocations;
        if (!impl.Check(vkBindImageMemory(impl.device, made->images[i], made->memory[i], 0), "vkBindImageMemory", error)) return false;
        VkImageViewCreateInfo view = Zeroed<VkImageViewCreateInfo>(VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO);
        view.image = made->images[i];
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = info.format;
        view.subresourceRange = {static_cast<VkImageAspectFlags>(i == 0 ? VK_IMAGE_ASPECT_COLOR_BIT : VK_IMAGE_ASPECT_DEPTH_BIT), 0, 1, 0, 1};
        if (!impl.Check(vkCreateImageView(impl.device, &view, nullptr, &made->views[i]), "vkCreateImageView", error)) return false;
    }
    attachments_ = std::move(made);
    return true;
}

//@own: the pass: both attachments cleared, every draw, the colour resolved into the texture
bool MeshContents::Record(const MeshProgram& program, const MeshScene& scene) {
    Context::Impl& impl = *context_.impl_;
    const auto fail = [&](const char* why) {
        if (impl.failure.empty()) impl.failure = why;
        return false;
    };
    if (scene.buffers.size() != program.buffers || scene.textures.size() != program.textures) return fail("MeshContents: other buffers or textures than the program's");
    const MeshPipeline* pipeline = PipelineOf(impl, program);
    if (pipeline == nullptr) return false;
    impl.frame->StopEncoders();
    std::string error;
    if (!context_.StartCommandBuffer(&error)) return fail(error.c_str());
    const VkDescriptorSet set = impl.SetOf(pipeline->set);
    if (set == VK_NULL_HANDLE) return false;
    std::vector<VkDescriptorBufferInfo> buffers;
    std::vector<VkDescriptorImageInfo> images;
    for (const BufferRange& range : scene.buffers) {
        if (impl.BufferOf(range) == VK_NULL_HANDLE) return fail("MeshContents: a range of no buffer");
        impl.Used(range);
        buffers.push_back({impl.BufferOf(range), range.offset, range.size});
    }
    for (Texture* texture : scene.textures) {
        if (texture == nullptr || texture->record == nullptr || !texture->uploaded) return fail("MeshContents: a texture never uploaded");
        impl.Used(*texture->record);
        const VkImageView view = program.light && texture->description.encodes ? texture->record->encoding : texture->record->whole;
        images.push_back({impl.samplers[static_cast<int>(SamplerKind::ClampToEdgeNoMip)], view, VK_IMAGE_LAYOUT_GENERAL});
    }
    std::vector<VkWriteDescriptorSet> writes;
    for (std::uint32_t i = 0; i < program.buffers + program.textures; ++i) {
        VkWriteDescriptorSet& write = writes.emplace_back(Zeroed<VkWriteDescriptorSet>(VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET));
        write.dstSet = set;
        write.dstBinding = i;
        write.descriptorCount = 1;
        write.descriptorType = i < program.buffers ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        if (i < program.buffers) write.pBufferInfo = &buffers[i];
        else write.pImageInfo = &images[i - program.buffers];
    }
    vkUpdateDescriptorSets(impl.device, static_cast<std::uint32_t>(writes.size()), writes.data(), 0, nullptr);

    SurfaceRecord& target = *texture_->record;
    impl.Used(target);
    attachments_->lastOrdinal = impl.submitted + 1;
    std::array<VkImageMemoryBarrier2, 2> barriers;
    for (std::size_t i = 0; i < 2; ++i) {
        barriers[i] = Zeroed<VkImageMemoryBarrier2>(VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2);
        barriers[i].srcStageMask = barriers[i].dstStageMask = VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT;
        barriers[i].srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT;
        barriers[i].dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
        barriers[i].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barriers[i].newLayout = VK_IMAGE_LAYOUT_GENERAL;
        barriers[i].srcQueueFamilyIndex = barriers[i].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barriers[i].image = attachments_->images[i];
        barriers[i].subresourceRange = {static_cast<VkImageAspectFlags>(i == 0 ? VK_IMAGE_ASPECT_COLOR_BIT : VK_IMAGE_ASPECT_DEPTH_BIT), 0, 1, 0, 1};
    }
    VkDependencyInfo dependency = Zeroed<VkDependencyInfo>(VK_STRUCTURE_TYPE_DEPENDENCY_INFO);
    dependency.imageMemoryBarrierCount = 2;
    dependency.pImageMemoryBarriers = barriers.data();
    vkCmdPipelineBarrier2(impl.commands, &dependency);

    VkRenderingAttachmentInfo color = Zeroed<VkRenderingAttachmentInfo>(VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO);
    color.imageView = attachments_->views[0];
    color.imageLayout = color.resolveImageLayout = VK_IMAGE_LAYOUT_GENERAL;
    color.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
    color.resolveImageView = program.linear ? target.encoding : target.attachments[0];
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    VkRenderingAttachmentInfo depth = Zeroed<VkRenderingAttachmentInfo>(VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO);
    depth.imageView = attachments_->views[1];
    depth.imageLayout = VK_IMAGE_LAYOUT_GENERAL;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.clearValue.depthStencil = {1.0f, 0};
    const VkRect2D area {{0, 0}, {static_cast<std::uint32_t>(width_), static_cast<std::uint32_t>(height_)}};
    VkRenderingInfo info = Zeroed<VkRenderingInfo>(VK_STRUCTURE_TYPE_RENDERING_INFO);
    info.renderArea = area;
    info.layerCount = 1;
    info.colorAttachmentCount = 1;
    info.pColorAttachments = &color;
    info.pDepthAttachment = &depth;
    vkCmdBeginRendering(impl.commands, &info);
    ++impl.encoders;
    // A viewport of negative height: y up.
    const VkViewport viewport {0.0f, static_cast<float>(height_), static_cast<float>(width_), -static_cast<float>(height_), 0.0f, 1.0f};
    vkCmdSetViewport(impl.commands, 0, 1, &viewport);
    vkCmdSetScissor(impl.commands, 0, 1, &area);
    vkCmdBindPipeline(impl.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->pipeline);
    vkCmdBindDescriptorSets(impl.commands, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->layout, 0, 1, &set, 0, nullptr);
    bool done = true;
    for (const MeshDraw& draw : scene.draws) {
        if (draw.constants.size() != program.constantBytes) {
            done = fail("MeshContents: other constants than the program's");
            break;
        }
        if (!draw.constants.empty())
            vkCmdPushConstants(impl.commands, pipeline->layout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, program.constantBytes, draw.constants.data());
        vkCmdDraw(impl.commands, draw.vertexCount, 1, draw.firstVertex, 0);
    }
    vkCmdEndRendering(impl.commands);
    impl.Barrier();
    Surface& surface = target.surface;
    surface.state = (surface.state & 0x3FFFFFFFu) | kHasContents;
    surface.seed = impl.seed;
    return done;
}

//@own: a texture drawn whole each time, in the open frame or in one of its own
Texture* MeshContents::Draw(const MeshProgram& program, int width, int height, const std::function<bool(Frame&, MeshScene&)>& record, std::string* error) {
    if (width <= 0 || height <= 0) {
        if (error != nullptr) *error = "MeshContents: a picture of no pixels";
        return nullptr;
    }
    if (texture_ == nullptr || width_ != width || height_ != height || linear_ != program.linear) {
        if (texture_ != nullptr) context_.ReleaseTexture(texture_);
        texture_ = context_.CreateTexture({width, height, PixelFormat::Bgra8Unorm, 1, program.linear}, error);
        if (texture_ == nullptr) return nullptr;
        width_ = width, height_ = height, linear_ = program.linear;
        if (!context_.MakeTextureImage(texture_, error) || !MakeAttachments(width, height, linear_, error)) {
            width_ = height_ = 0;   // made again by the next call
            return nullptr;
        }
    }
    // Drawn again after it was settled.
    if (!attachments_ && !MakeAttachments(width, height, linear_, error)) return nullptr;
    Context::Impl& impl = *context_.impl_;
    const bool inside = impl.frameOpen;
    Frame* frame = inside ? impl.frame.get() : context_.BeginFrame(error);
    if (frame == nullptr) return nullptr;
    MeshScene scene;
    bool done = record(*frame, scene) && Record(program, scene);
    if (!done && impl.failure.empty()) impl.failure = "MeshContents: the scene was not recorded";
    if (!done && error != nullptr) *error = impl.failure;
    if (!inside && !context_.EndFrame(FrameEnd::Submit, error)) done = false;
    if (!done) return nullptr;
    texture_->uploaded = true;
    texture_->seed = ++seed_;
    return texture_;
}

} // namespace Glassier::Render
