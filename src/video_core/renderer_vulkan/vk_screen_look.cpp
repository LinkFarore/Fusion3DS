// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <array>
#include <cstring>
#include <stdexcept>
#include <vector>
#include "common/logging/log.h"
#include "video_core/renderer_vulkan/renderer_vulkan.h"
#include "video_core/renderer_vulkan/vk_render_manager.h"
#include "video_core/renderer_vulkan/vk_resource_pool.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_screen_look.h"
#include "video_core/renderer_vulkan/vk_shader_util.h"
#include "video_core/renderer_vulkan/vk_stream_buffer.h"

#include "video_core/host_shaders/full_screen_triangle_vert.h"
#include "video_core/host_shaders/screen_look_frag.h"
#include "video_core/host_shaders/screen_shrink_frag.h"

#include <vk_mem_alloc.h>

namespace Vulkan {

namespace {

using namespace Fusion::Look;

constexpr u32 MaxLevels = 5;
constexpr u64 BlockBufferSize = 64 * 1024;
constexpr u32 SetCount = 32;

constexpr std::array<vk::DescriptorSetLayoutBinding, 3> LookBindings = {{
    {0, vk::DescriptorType::eCombinedImageSampler, 1, vk::ShaderStageFlagBits::eFragment},
    {1, vk::DescriptorType::eCombinedImageSampler, 1, vk::ShaderStageFlagBits::eFragment},
    {2, vk::DescriptorType::eUniformBuffer, 1, vk::ShaderStageFlagBits::eFragment},
}};

constexpr std::array<vk::DescriptorSetLayoutBinding, 1> ShrinkBindings = {{
    {0, vk::DescriptorType::eCombinedImageSampler, 1, vk::ShaderStageFlagBits::eFragment},
}};

constexpr vk::ShaderStageFlags PushStages =
    vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment;

vk::UniquePipelineLayout MakeLayout(vk::Device device, const vk::DescriptorSetLayout& set_layout,
                                    std::size_t push_size) {
    const vk::PushConstantRange push_range = {
        .stageFlags = PushStages,
        .offset = 0,
        .size = static_cast<u32>(push_size),
    };
    return device.createPipelineLayoutUnique({
        .setLayoutCount = 1,
        .pSetLayouts = &set_layout,
        .pushConstantRangeCount = 1,
        .pPushConstantRanges = &push_range,
    });
}

/// Reads what was drawn before, and is read by what comes next, so it needs no other barriers.
vk::UniqueRenderPass MakeShrinkPass(vk::Device device) {
    const vk::AttachmentDescription attachment = {
        .format = vk::Format::eR8G8B8A8Unorm,
        .samples = vk::SampleCountFlagBits::e1,
        .loadOp = vk::AttachmentLoadOp::eDontCare,
        .storeOp = vk::AttachmentStoreOp::eStore,
        .stencilLoadOp = vk::AttachmentLoadOp::eDontCare,
        .stencilStoreOp = vk::AttachmentStoreOp::eDontCare,
        .initialLayout = vk::ImageLayout::eUndefined,
        .finalLayout = vk::ImageLayout::eGeneral,
    };
    const vk::AttachmentReference color = {
        .attachment = 0,
        .layout = vk::ImageLayout::eGeneral,
    };
    const vk::SubpassDescription subpass = {
        .pipelineBindPoint = vk::PipelineBindPoint::eGraphics,
        .colorAttachmentCount = 1,
        .pColorAttachments = &color,
    };
    const std::array dependencies = {
        vk::SubpassDependency{
            .srcSubpass = VK_SUBPASS_EXTERNAL,
            .dstSubpass = 0,
            .srcStageMask = vk::PipelineStageFlagBits::eFragmentShader,
            .dstStageMask = vk::PipelineStageFlagBits::eColorAttachmentOutput,
            .srcAccessMask = vk::AccessFlagBits::eShaderRead,
            .dstAccessMask = vk::AccessFlagBits::eColorAttachmentWrite,
        },
        vk::SubpassDependency{
            .srcSubpass = 0,
            .dstSubpass = VK_SUBPASS_EXTERNAL,
            .srcStageMask = vk::PipelineStageFlagBits::eColorAttachmentOutput,
            .dstStageMask = vk::PipelineStageFlagBits::eFragmentShader,
            .srcAccessMask = vk::AccessFlagBits::eColorAttachmentWrite,
            .dstAccessMask = vk::AccessFlagBits::eShaderRead,
        },
    };
    return device.createRenderPassUnique({
        .attachmentCount = 1,
        .pAttachments = &attachment,
        .subpassCount = 1,
        .pSubpasses = &subpass,
        .dependencyCount = static_cast<u32>(dependencies.size()),
        .pDependencies = dependencies.data(),
    });
}

vk::UniqueShaderModule MakeShader(vk::Device device, std::string_view code,
                                  vk::ShaderStageFlagBits stage) {
    const vk::ShaderModule module = Compile(code, stage, device);
    if (!module) {
        throw std::runtime_error("a shader did not compile");
    }
    return vk::UniqueShaderModule{module, device};
}

/// With is_present it draws like the pipelines of the usual picture: a strip of two triangles with
/// the vertices of RendererVulkan, blended with the constant alpha. Otherwise one triangle over
/// everything, without vertices or blending.
vk::UniquePipeline MakePipeline(vk::Device device, vk::ShaderModule vertex_shader,
                                vk::ShaderModule fragment_shader, vk::PipelineLayout layout,
                                vk::RenderPass render_pass, bool is_present) {
    const std::array stages = {
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eVertex,
            .module = vertex_shader,
            .pName = "main",
        },
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eFragment,
            .module = fragment_shader,
            .pName = "main",
        },
    };
    const vk::VertexInputBindingDescription binding = {
        .binding = 0,
        .stride = sizeof(f32) * 4,
        .inputRate = vk::VertexInputRate::eVertex,
    };
    const std::array attributes = {
        vk::VertexInputAttributeDescription{
            .location = 0,
            .binding = 0,
            .format = vk::Format::eR32G32Sfloat,
            .offset = 0,
        },
        vk::VertexInputAttributeDescription{
            .location = 1,
            .binding = 0,
            .format = vk::Format::eR32G32Sfloat,
            .offset = sizeof(f32) * 2,
        },
    };
    const vk::PipelineVertexInputStateCreateInfo vertices = {
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &binding,
        .vertexAttributeDescriptionCount = static_cast<u32>(attributes.size()),
        .pVertexAttributeDescriptions = attributes.data(),
    };
    const vk::PipelineVertexInputStateCreateInfo no_vertices = {};
    const vk::PipelineInputAssemblyStateCreateInfo assembly = {
        .topology = is_present ? vk::PrimitiveTopology::eTriangleStrip
                               : vk::PrimitiveTopology::eTriangleList,
        .primitiveRestartEnable = false,
    };
    const vk::PipelineViewportStateCreateInfo viewport = {
        .viewportCount = 1,
        .scissorCount = 1,
    };
    const vk::PipelineRasterizationStateCreateInfo rasterization = {
        .cullMode = vk::CullModeFlagBits::eNone,
        .frontFace = vk::FrontFace::eClockwise,
        .lineWidth = 1.0f,
    };
    const vk::PipelineMultisampleStateCreateInfo multisampling = {
        .rasterizationSamples = vk::SampleCountFlagBits::e1,
    };
    const vk::PipelineDepthStencilStateCreateInfo depth = {
        .depthTestEnable = false,
        .depthWriteEnable = false,
        .depthCompareOp = vk::CompareOp::eAlways,
    };
    const vk::PipelineColorBlendAttachmentState attachment = {
        .blendEnable = is_present,
        .srcColorBlendFactor = vk::BlendFactor::eConstantAlpha,
        .dstColorBlendFactor = vk::BlendFactor::eOneMinusConstantAlpha,
        .colorBlendOp = vk::BlendOp::eAdd,
        .srcAlphaBlendFactor = vk::BlendFactor::eConstantAlpha,
        .dstAlphaBlendFactor = vk::BlendFactor::eOneMinusConstantAlpha,
        .alphaBlendOp = vk::BlendOp::eAdd,
        .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                          vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA,
    };
    const vk::PipelineColorBlendStateCreateInfo blending = {
        .attachmentCount = 1,
        .pAttachments = &attachment,
    };
    const std::array dynamic_states = {
        vk::DynamicState::eViewport,
        vk::DynamicState::eScissor,
        vk::DynamicState::eBlendConstants,
    };
    const vk::PipelineDynamicStateCreateInfo dynamic = {
        .dynamicStateCount = is_present ? 3u : 2u,
        .pDynamicStates = dynamic_states.data(),
    };
    const vk::GraphicsPipelineCreateInfo info = {
        .stageCount = static_cast<u32>(stages.size()),
        .pStages = stages.data(),
        .pVertexInputState = is_present ? &vertices : &no_vertices,
        .pInputAssemblyState = &assembly,
        .pViewportState = &viewport,
        .pRasterizationState = &rasterization,
        .pMultisampleState = &multisampling,
        .pDepthStencilState = &depth,
        .pColorBlendState = &blending,
        .pDynamicState = &dynamic,
        .layout = layout,
        .renderPass = render_pass,
    };
    auto [result, pipeline] = device.createGraphicsPipelineUnique({}, info);
    if (result != vk::Result::eSuccess) {
        throw std::runtime_error("a pipeline was not made: " + vk::to_string(result));
    }
    return std::move(pipeline);
}

vk::UniqueSampler MakeSampler(vk::Device device) {
    return device.createSamplerUnique({
        .magFilter = vk::Filter::eLinear,
        .minFilter = vk::Filter::eLinear,
        .mipmapMode = vk::SamplerMipmapMode::eLinear,
        .addressModeU = vk::SamplerAddressMode::eClampToEdge,
        .addressModeV = vk::SamplerAddressMode::eClampToEdge,
        .addressModeW = vk::SamplerAddressMode::eClampToEdge,
        .maxLod = static_cast<f32>(MaxLevels - 1),
    });
}

/// A screen with one pixel for each pixel of the console, and smaller levels of it
class SmallPicture {
public:
    SmallPicture(const Instance& instance, vk::RenderPass render_pass, Cells cells_)
        : cells{cells_}, allocator{instance.GetAllocator()} {
        const vk::Device device = instance.GetDevice();
        const auto image_info = static_cast<VkImageCreateInfo>(vk::ImageCreateInfo{
            .imageType = vk::ImageType::e2D,
            .format = vk::Format::eR8G8B8A8Unorm,
            .extent = {cells.width, cells.height, 1},
            .mipLevels = MaxLevels,
            .arrayLayers = 1,
            .samples = vk::SampleCountFlagBits::e1,
            .usage = vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eColorAttachment,
        });
        const VmaAllocationCreateInfo allocation_info = {
            .flags = VMA_ALLOCATION_CREATE_WITHIN_BUDGET_BIT,
            .usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE,
        };
        const VkResult result =
            vmaCreateImage(allocator, &image_info, &allocation_info, &image, &allocation, nullptr);
        if (result != VK_SUCCESS) {
            throw std::runtime_error("no memory for a small picture");
        }
        const auto make_view = [&](u32 first, u32 count) {
            return device.createImageViewUnique({
                .image = vk::Image{image},
                .viewType = vk::ImageViewType::e2D,
                .format = vk::Format::eR8G8B8A8Unorm,
                .subresourceRange{
                    .aspectMask = vk::ImageAspectFlagBits::eColor,
                    .baseMipLevel = first,
                    .levelCount = count,
                    .baseArrayLayer = 0,
                    .layerCount = 1,
                },
            });
        };
        try {
            all_levels = make_view(0, MaxLevels);
            for (u32 level = 0; level < MaxLevels; ++level) {
                const Cells size = LevelSize(cells, level);
                levels[level] = make_view(level, 1);
                framebuffers[level] = device.createFramebufferUnique({
                    .renderPass = render_pass,
                    .attachmentCount = 1,
                    .pAttachments = &*levels[level],
                    .width = size.width,
                    .height = size.height,
                    .layers = 1,
                });
            }
        } catch (...) {
            Free();
            throw;
        }
    }
    ~SmallPicture() {
        Free();
    }

    SmallPicture(const SmallPicture&) = delete;
    SmallPicture& operator=(const SmallPicture&) = delete;

    const Cells cells;
    vk::UniqueImageView all_levels;
    std::array<vk::UniqueImageView, MaxLevels> levels;
    std::array<vk::UniqueFramebuffer, MaxLevels> framebuffers;
    bool is_done = false;

private:
    void Free() {
        framebuffers = {};
        levels = {};
        all_levels = {};
        vmaDestroyImage(allocator, image, allocation);
    }

    VmaAllocator allocator;
    VmaAllocation allocation{};
    VkImage image{};
};

} // Anonymous namespace

struct LookDrawer::Parts {
    Parts(const Instance& instance, Scheduler& scheduler, vk::RenderPass present_pass,
          vk::ShaderModule present_vertex_shader)
        : device{instance.GetDevice()},
          look_heap{instance, scheduler.GetMasterSemaphore(), LookBindings, SetCount},
          shrink_heap{instance, scheduler.GetMasterSemaphore(), ShrinkBindings, SetCount},
          blocks{instance, scheduler, vk::BufferUsageFlagBits::eUniformBuffer, BlockBufferSize},
          look_layout{MakeLayout(device, look_heap.Layout(), sizeof(PresentUniformData))},
          shrink_layout{MakeLayout(device, shrink_heap.Layout(), sizeof(ShrinkBlock))},
          shrink_pass{MakeShrinkPass(device)},
          look_shader{MakeShader(device, HostShaders::SCREEN_LOOK_FRAG,
                                 vk::ShaderStageFlagBits::eFragment)},
          triangle_shader{MakeShader(device, HostShaders::FULL_SCREEN_TRIANGLE_VERT,
                                     vk::ShaderStageFlagBits::eVertex)},
          shrink_shader{MakeShader(device, HostShaders::SCREEN_SHRINK_FRAG,
                                   vk::ShaderStageFlagBits::eFragment)},
          look_pipeline{MakePipeline(device, present_vertex_shader, *look_shader, *look_layout,
                                     present_pass, true)},
          shrink_pipeline{MakePipeline(device, *triangle_shader, *shrink_shader, *shrink_layout,
                                       *shrink_pass, false)},
          sampler{MakeSampler(device)} {
        // One for each screen, so that memory that is too low shows here and not while playing.
        for (u32 i = 0; i < small.size(); ++i) {
            small[i] = std::make_unique<SmallPicture>(instance, *shrink_pass, CellsOf(i == 2));
        }
    }

    vk::Device device;
    DescriptorHeap look_heap;
    DescriptorHeap shrink_heap;
    StreamBuffer blocks;
    vk::UniquePipelineLayout look_layout;
    vk::UniquePipelineLayout shrink_layout;
    vk::UniqueRenderPass shrink_pass;
    vk::UniqueShaderModule look_shader;
    vk::UniqueShaderModule triangle_shader;
    vk::UniqueShaderModule shrink_shader;
    vk::UniquePipeline look_pipeline;
    vk::UniquePipeline shrink_pipeline;
    vk::UniqueSampler sampler;
    std::array<std::unique_ptr<SmallPicture>, 3> small;
};

LookDrawer::LookDrawer(const Instance& instance_, Scheduler& scheduler_,
                       RenderManager& renderpass_cache_, DescriptorUpdateQueue& update_queue_)
    : instance{instance_}, scheduler{scheduler_}, renderpass_cache{renderpass_cache_},
      update_queue{update_queue_} {
    SetDriverFailed(false);
}

LookDrawer::~LookDrawer() = default;

bool LookDrawer::Update(vk::RenderPass present_pass, vk::ShaderModule present_vertex_shader) {
    const bool was_on = is_on;
    const bool is_new = Take(look);
    is_on = !IsOff(look) && !has_failed;
    if (!is_on) {
        return was_on;
    }

    try {
        if (!parts) {
            parts =
                std::make_unique<Parts>(instance, scheduler, present_pass, present_vertex_shader);
        }
        for (u32 i = 0; i < parts->small.size(); ++i) {
            auto& small = parts->small[i];
            small->is_done = false;
            const Cells cells = CellsOf(i == 2);
            if (small->cells.width != cells.width || small->cells.height != cells.height) {
                // Another widescreen setting. The old picture may still be in use.
                scheduler.Finish();
                small = std::make_unique<SmallPicture>(instance, *parts->shrink_pass, cells);
            }
        }
    } catch (const std::exception& error) {
        LOG_ERROR(Render_Vulkan, "The look of the screen stays off, the driver cannot draw it: {}",
                  error.what());
        has_failed = true;
        SetDriverFailed(true);
        is_on = false;
        scheduler.Finish();
        parts.reset();
        return was_on;
    }
    return is_new;
}

void LookDrawer::Shrink(u32 screen_id, vk::ImageView screen,
                        const Common::Rectangle<f32>& texcoords) {
    SmallPicture& small = *parts->small[screen_id];
    const u32 count = LevelsNeeded(look);
    if (count == 0 || small.is_done) {
        return;
    }
    small.is_done = true;

    renderpass_cache.EndRendering();
    for (u32 level = 0; level < count; ++level) {
        const auto set = parts->shrink_heap.Commit();
        update_queue.AddImageSampler(set, 0, 0, level == 0 ? screen : *small.levels[level - 1],
                                     *parts->sampler);
        const ShrinkBlock block = level == 0 ? MakeShrinkBlock(texcoords, small.cells)
                                             : MakeShrinkBlock(small.cells, level);
        scheduler.Record([this, set, block, size = LevelSize(small.cells, level),
                          framebuffer = *small.framebuffers[level]](vk::CommandBuffer cmdbuf) {
            const vk::Rect2D area = {{0, 0}, {size.width, size.height}};
            const vk::Viewport viewport = {
                .width = static_cast<f32>(size.width),
                .height = static_cast<f32>(size.height),
                .maxDepth = 1.0f,
            };
            cmdbuf.beginRenderPass(
                {
                    .renderPass = *parts->shrink_pass,
                    .framebuffer = framebuffer,
                    .renderArea = area,
                },
                vk::SubpassContents::eInline);
            cmdbuf.bindPipeline(vk::PipelineBindPoint::eGraphics, *parts->shrink_pipeline);
            cmdbuf.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *parts->shrink_layout, 0,
                                      set, {});
            cmdbuf.setViewport(0, viewport);
            cmdbuf.setScissor(0, area);
            cmdbuf.pushConstants(*parts->shrink_layout, PushStages, 0, sizeof(block), &block);
            cmdbuf.draw(3, 1, 0, 0);
            cmdbuf.endRenderPass();
        });
    }
    scheduler.MakeDirty(StateFlags::Pipeline);
}

void LookDrawer::Bind(u32 screen_id, vk::ImageView screen, vk::Sampler screen_sampler,
                      const Common::Rectangle<f32>& texcoords, f32 width, f32 height) {
    const SmallPicture& small = *parts->small[screen_id];
    const LookBlock block = MakeLookBlock(look, {small.cells, texcoords, width, height});
    auto [data, offset, invalidate] =
        parts->blocks.Map(sizeof(block), instance.UniformMinAlignment());
    std::memcpy(data, &block, sizeof(block));
    parts->blocks.Commit(sizeof(block));

    // Something has to be bound also when the look reads no small picture. Levels that were not
    // drawn must not be.
    const u32 count = small.is_done ? LevelsNeeded(look) : 0;
    const vk::ImageView small_view = count == 0   ? screen
                                     : count == 1 ? *small.levels[0]
                                                  : *small.all_levels;

    const auto set = parts->look_heap.Commit();
    update_queue.AddImageSampler(set, 0, 0, screen, screen_sampler);
    update_queue.AddImageSampler(set, 1, 0, small_view, *parts->sampler);
    update_queue.AddBuffer(set, 2, parts->blocks.Handle(), offset, sizeof(block),
                           vk::DescriptorType::eUniformBuffer);
    scheduler.Record([this, set](vk::CommandBuffer cmdbuf) {
        cmdbuf.bindPipeline(vk::PipelineBindPoint::eGraphics, *parts->look_pipeline);
        cmdbuf.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *parts->look_layout, 0, set,
                                  {});
    });
}

} // namespace Vulkan
