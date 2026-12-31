// Copyright 2022-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <optional>
#include <unordered_map>
#include <unordered_set>
#include "video_core/rasterizer_accelerated.h"
#include "video_core/renderer_vulkan/vk_descriptor_update_queue.h"
#include "video_core/renderer_vulkan/vk_pipeline_cache.h"
#include "video_core/renderer_vulkan/vk_render_manager.h"
#include "video_core/renderer_vulkan/vk_stream_buffer.h"
#include "video_core/renderer_vulkan/vk_texture_runtime.h"

namespace Frontend {
class EmuWindow;
}

namespace VideoCore {
class CustomTexManager;
class RendererBase;
} // namespace VideoCore

namespace Pica {
struct DisplayTransferConfig;
struct MemoryFillConfig;
struct FramebufferConfig;
} // namespace Pica

namespace Vulkan {

struct ScreenInfo;

class Instance;
class Scheduler;
class RenderManager;

class RasterizerVulkan : public VideoCore::RasterizerAccelerated {
public:
    explicit RasterizerVulkan(Memory::MemorySystem& memory, Pica::PicaCore& pica,
                              VideoCore::CustomTexManager& custom_tex_manager,
                              VideoCore::RendererBase& renderer, Frontend::EmuWindow& emu_window,
                              const Instance& instance, Scheduler& scheduler,
                              RenderManager& renderpass_cache, DescriptorUpdateQueue& update_queue,
                              u32 image_count);
    ~RasterizerVulkan() override;

    void TickFrame();
    void LoadDefaultDiskResources(const std::atomic_bool& stop_loading,
                                  const VideoCore::DiskResourceLoadCallback& callback) override;

    void DrawTriangles() override;
    void FlushAll() override;
    void FlushRegion(PAddr addr, u32 size) override;
    void InvalidateRegion(PAddr addr, u32 size) override;
    void FlushAndInvalidateRegion(PAddr addr, u32 size) override;
    void ClearAll(bool flush) override;
    bool AccelerateDisplayTransfer(const Pica::DisplayTransferConfig& config) override;
    bool AccelerateTextureCopy(const Pica::DisplayTransferConfig& config) override;
    bool AccelerateFill(const Pica::MemoryFillConfig& config) override;
    bool KeepPicture(u32 number, const Pica::DisplayTransferConfig& config) override;
    void ShowPicture(std::optional<u32> number) override;
    bool AccelerateDisplay(const Pica::FramebufferConfig& config, PAddr framebuffer_addr,
                           u32 pixel_stride, ScreenInfo& screen_info);
    bool AccelerateDrawBatch(bool is_indexed) override;
    void DrawOcclusion(const Fusion::OcclusionView& view) override;
    void BeginShadows(u32 scene) override;
    void DrawShadows(u32 scene, const Fusion::ShadowView& view,
                     const Fusion::ShadowRows& rows) override;
    void DropShadows(u32 scene) override;

    /// Switches the disk resources to the specified title
    void SwitchDiskResources(u64 title_id) override;

    bool DiskResourcesLoadCrashed(u64 title_id) override;

private:
    /// Syncs pipeline state from PICA registers
    void SyncDrawState();

    /// Syncs and uploads the lighting, fog and proctex LUTs
    void SyncAndUploadLUTs();
    void SyncAndUploadLUTsLF();

    /// Syncs all enabled PICA texture units
    void SyncTextureUnits(const Framebuffer* framebuffer);

    /// Syncs all utility textures in the fragment shader.
    void SyncUtilityTextures(const Framebuffer* framebuffer);

    /// Binds the PICA shadow cube required for shadow mapping
    void BindShadowCube(const Pica::TexturingRegs::FullTextureConfig& texture,
                        vk::DescriptorSet texture_set);

    /// Binds a texture cube to texture unit 0
    void BindTextureCube(const Pica::TexturingRegs::FullTextureConfig& texture,
                         vk::DescriptorSet texture_set);

    /// Upload the uniform blocks to the uniform buffer object
    void UploadUniforms(bool accelerate_draw);

    /// Generic draw function for DrawTriangles and AccelerateDrawBatch
    bool Draw(bool accelerate, bool is_indexed);

    /// Internal implementation for AccelerateDrawBatch
    bool AccelerateDrawBatchInternal(bool is_indexed);

    struct DrawParams {
        u32 vertex_count;
        s32 vertex_offset;
        u32 binding_count;
        std::array<u32, 16> bindings;
        bool is_indexed;
    };
    void RecordDraw(const DrawParams& params);
    void BindIndexBuffer(u32 offset, vk::IndexType type);

    /// Setup index array for AccelerateDrawBatch
    void SetupIndexArray();

    /// Setup vertex array for AccelerateDrawBatch
    void SetupVertexArray();

    /// Setup the fixed attribute emulation in vulkan
    void SetupFixedAttribs();

    /// Fusion3DS: keeps what was just drawn, as it throws a shadow
    void KeepShadowCaster(const Fusion::ShadowCaster& caster, bool is_indexed, u32 vertex_count,
                          s32 vertex_offset);
    bool KeepsShadows(const Fusion::ShadowCaster& caster) const;
    /// Makes the pipeline that draws it into the shadow map, and returns the shaders for it
    PipelineCache::Bindings PrepareShadow(const Fusion::ShadowCaster& caster, PipelineInfo& info);

    /// Fusion3DS: draws what was kept as the sun sees it. Returns nullptr if there is nothing.
    struct ShadowMap;
    ShadowMap* DrawShadowMap(u32 scene, const Fusion::ShadowRows& rows);

    /// Fusion3DS: the processor makes vertices while the driver still makes the pipeline for them,
    /// see vk_processor_first.h
    static bool HasProcessorFirst(const Instance& instance, Scheduler& scheduler);
    /// Finds the pipeline for an accelerated draw. If it has to be the small one, this makes the
    /// vertices for it.
    void ChoosePipeline(bool is_indexed);
    bool IsShadowBuilt();
    bool CanShade();
    bool ShadeDraw(bool is_indexed);

    /// Setup vertex shader for AccelerateDrawBatch
    bool SetupVertexShader();

    /// Setup geometry shader for AccelerateDrawBatch
    bool SetupGeometryShader();

    /// Creates the vertex layout struct used for software shader pipelines
    void MakeSoftwareVertexLayout();

private:
    const Instance& instance;
    Scheduler& scheduler;
    RenderManager& renderpass_cache;
    DescriptorUpdateQueue& update_queue;
    const bool processor_first; ///< Fusion3DS: is on, and the graphics card is exact enough
    PipelineCache pipeline_cache;
    TextureRuntime runtime;
    RasterizerCache res_cache;

    VertexLayout software_layout;
    std::array<u32, 16> binding_offsets{};
    u32 index_offset{};
    vk::IndexType index_type{};
    std::array<bool, 16> enable_attributes{};
    std::array<vk::Buffer, 16> vertex_buffers;
    VertexArrayInfo vertex_info;
    PipelineInfo pipeline_info{};

    StreamBuffer stream_buffer;     ///< Vertex+Index buffer
    StreamBuffer uniform_buffer;    ///< Uniform buffer
    StreamBuffer texture_buffer;    ///< Texture buffer
    StreamBuffer texture_lf_buffer; ///< Texture Light-Fog buffer
    vk::UniqueBufferView texture_lf_view;
    vk::UniqueBufferView texture_rg_view;
    vk::UniqueBufferView texture_rgba_view;
    vk::DeviceSize uniform_buffer_alignment;
    u32 uniform_size_aligned_vs_pica;
    u32 uniform_size_aligned_vs;
    u32 uniform_size_aligned_fs;
    bool async_shaders{false};

    /// Fusion3DS: what ChoosePipeline has chosen for this draw
    GraphicsPipeline* chosen_pipeline{};
    bool is_from_processor{false};
    bool is_quickly_built{false};
    /// The vertices that the card would have read
    VertexLayout card_layout{};
    /// Of each vertex shader that was asked for, together with the bools that the game had set, see
    /// fusion/gfx/exact_position.h
    std::unordered_map<u64, std::optional<u64>> exact_outputs;
    /// Pipelines whose things have a shadow pipeline that is ready too
    std::unordered_set<u64> built_shadows;

    /// Fusion3DS: what the sun sees, see fusion/gfx/sun.h
    struct ShadowMap {
        ShadowMap(TextureRuntime& runtime, u32 size);

        Surface surface;
        Framebuffer framebuffer;
    };
    /// The second is for the setting "Lighter Effects". Each is made when it is needed.
    std::array<std::unique_ptr<ShadowMap>, 2> shadow_maps;

    /// Fusion3DS: the textures of the last draw
    struct Textures {
        std::array<std::pair<vk::ImageView, vk::Sampler>, 3> units;
        bool is_all; ///< Its fragment shader needs no others.
    };
    Textures last_textures{};

    /// Fusion3DS: a draw that throws a shadow. Its vertices and uniforms are still in the buffers.
    struct ShadowDraw {
        PipelineInfo info;
        PipelineCache::Bindings bindings;
        std::array<u32, 16> binding_offsets;
        u32 vertex_count;
        s32 vertex_offset;
        u32 index_offset;
        vk::IndexType index_type;
        bool is_indexed;
        bool has_holes;
        bool is_from_processor;
        bool is_round;
        u32 vertex_uniforms;   ///< Which of those in the scene it has
        u32 fragment_uniforms; ///< The same if it has holes
        Textures textures;
    };
    struct ShadowScene {
        bool is_whole = false; ///< Nothing of it is missing
        u64 vertex_position = 0;
        u64 uniform_position = 0;
        u64 tick = 0;
        u64 frame = 0;
        std::vector<ShadowDraw> draws;
        std::vector<Pica::Shader::Generator::VSUniformData> vertex_uniforms;
        std::vector<Pica::Shader::Generator::FSUniformData> fragment_uniforms;
    };
    std::array<ShadowScene, Fusion::ShadowScenes> shadow_scenes;
    u64 frame = 0;        ///< Fusion3DS: how many pictures were shown
    u64 uniform_tick = 0; ///< Fusion3DS: when the uniforms were put into the buffer
};

} // namespace Vulkan
