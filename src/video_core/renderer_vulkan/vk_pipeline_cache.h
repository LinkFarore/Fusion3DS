// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <bitset>
#include <chrono>
#include <mutex>
#include <unordered_set>

#include "common/build_queue.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/renderer_vulkan/vk_graphics_pipeline.h"
#include "video_core/renderer_vulkan/vk_resource_pool.h"
#include "video_core/renderer_vulkan/vk_shader_disk_cache.h"
#include "video_core/shader/generator/pica_fs_config.h"
#include "video_core/shader/generator/profile.h"
#include "video_core/shader/generator/shader_gen.h"

namespace Pica {
struct RegsInternal;
struct ShaderSetup;
} // namespace Pica

namespace Vulkan {

class Instance;
class Scheduler;
class RenderManager;
class DescriptorUpdateQueue;

enum class DescriptorHeapType : u32 {
    Buffer,
    Texture,
    Utility,
};

/**
 * Stores a collection of rasterizer pipelines used during rendering.
 */
class PipelineCache {
    static constexpr u32 NumRasterizerSets = 3;
    static constexpr u32 NumDescriptorHeaps = 3;
    static constexpr u32 NumDynamicOffsets = 3;

public:
    /// Fusion3DS: with exact_positions, a card that passes the check in vk_exact_check.h puts all
    /// corners where the processor puts them
    explicit PipelineCache(const Instance& instance, Scheduler& scheduler,
                           RenderManager& renderpass_cache, DescriptorUpdateQueue& update_queue,
                           bool exact_positions = false);
    ~PipelineCache();

    /// Acquires and binds a free descriptor set from the appropriate heap.
    vk::DescriptorSet Acquire(DescriptorHeapType type) {
        const u32 index = static_cast<u32>(type);
        const auto descriptor_set = descriptor_heaps[index].Commit();
        bound_descriptor_sets[index] = descriptor_set;
        return descriptor_set;
    }

    /// Fusion3DS: the shaders and all that they read, to draw the same thing once more later
    struct Bindings {
        std::array<u64, MAX_SHADER_STAGES> shader_hashes;
        std::array<Shader*, MAX_SHADER_STAGES> shaders;
        std::array<vk::DescriptorSet, NumRasterizerSets> descriptor_sets;
        std::array<u32, NumDynamicOffsets> offsets;
    };
    Bindings GetBindings() const {
        return {shader_hashes, current_shaders, bound_descriptor_sets, offsets};
    }
    void SetBindings(const Bindings& to) {
        shader_hashes = to.shader_hashes;
        current_shaders = to.shaders;
        bound_descriptor_sets = to.descriptor_sets;
        offsets = to.offsets;
    }

    /// Sets the dynamic offset for the uniform buffer at binding
    void UpdateRange(u8 binding, u32 offset) {
        offsets[binding] = offset;
    }

    /// Loads the driver pipeline cache and the disk shader cache.
    /// Fusion3DS: with a callback, it waits that long for the pipelines that the game is known to
    /// need. The rest is built while the game runs.
    void LoadCache(const std::atomic_bool& stop_loading = std::atomic_bool{false},
                   const VideoCore::DiskResourceLoadCallback& callback = {},
                   std::chrono::milliseconds most_time = VideoCore::MostTimeForKnownShaders);

    /// Switches the driver pipeline cache and the shader disk cache to the specified title
    void SwitchCache(u64 title_id, const std::atomic_bool& stop_loading = std::atomic_bool{false},
                     const VideoCore::DiskResourceLoadCallback& callback = {});

    /// Returns true when the emulator crashed the last time it loaded the caches of the title, or
    /// two times in a row while the driver built its pipelines
    bool LoadCacheCrashed(u64 title_id) const;

    /// Fusion3DS: call it for each refresh of the screen. Writes the driver's cache to its file
    /// from time to time, so that a crash does not lose what was built.
    void TickFrame(std::chrono::seconds time_between_saves = std::chrono::minutes{5});

    /// Binds a pipeline using the provided information
    bool BindPipeline(PipelineInfo& info, bool wait_built = false);

    /// Fusion3DS: the two halves of BindPipeline. Find returns the pipeline, which may not be built
    /// yet. With `remember` false, the next start of the game does not know of it.
    GraphicsPipeline* Find(PipelineInfo& info, bool remember = true);
    bool Bind(GraphicsPipeline* pipeline, const PipelineInfo& info, bool wait_built);

    /// Fusion3DS: whether the driver has made a pipeline with the shaders of this one
    bool HasBuiltWithSameShaders(const GraphicsPipeline& pipeline) const {
        return curr_disk_cache->HasBuiltWithSameShaders(pipeline);
    }

    Pica::Shader::Generator::ExtraVSConfig CalcExtraConfig(
        const Pica::Shader::Generator::PicaVSConfig& config);

    /// Binds a PICA decompiled vertex shader
    bool UseProgrammableVertexShader(const Pica::RegsInternal& regs, Pica::ShaderSetup& setup,
                                     const VertexLayout& layout);

    /// Binds a passthrough vertex shader
    void UseTrivialVertexShader();

    /// Binds a PICA decompiled geometry shader
    bool UseFixedGeometryShader(const Pica::RegsInternal& regs);

    /// Binds a passthrough geometry shader
    void UseTrivialGeometryShader();

    /// Binds a fragment shader generated from PICA state
    void UseFragmentShader(const Pica::RegsInternal& regs, const Pica::Shader::UserConfig& user);

    /// Queries which channels need min/max blend emulation in the fragment shader
    void QueryBlendEmulation(const Pica::RegsInternal& regs, bool& rgb_emulation,
                             bool& alpha_emulation) const;

    /// Gets the current program ID
    u64 GetProgramID() const {
        return current_program_id;
    }

    void SetProgramID(u64 program_id) {
        current_program_id = program_id;
    }

    void SetAccurateMul(bool _accurate_mul) {
        profile.enable_accurate_mul = _accurate_mul;
    }

private:
    friend ShaderDiskCache;

    /// Loads the driver pipeline cache
    void LoadDriverPipelineDiskCache(const std::atomic_bool& stop_loading = std::atomic_bool{false},
                                     const VideoCore::DiskResourceLoadCallback& callback = {});

    /// Stores the generated pipeline cache
    void SaveDriverPipelineDiskCache();

    /// Fusion3DS: writes a cache of the driver to a file. Also for the threads of pipeline_queue.
    void WriteDriverCache(vk::PipelineCache cache, const std::string& path);

    /// Returns the path of the file with the driver's cache for the current title
    std::string GetDriverCachePath() const;

    /// Fusion3DS: returns when nothing uses the lists and the driver's cache any longer, so that
    /// others can take their place
    void StopBuilds();

    /// Fusion3DS: has all known pipelines of the current list built
    void BuildKnownPipelines();

    /// Fusion3DS: waits for the pipelines that BuildKnownPipelines had to queue
    void WaitKnownPipelines(const std::atomic_bool& stop_loading,
                            const VideoCore::DiskResourceLoadCallback& callback,
                            std::chrono::milliseconds most_time);

    /// Loads the shader disk cache
    void LoadDiskCache(const std::atomic_bool& stop_loading = std::atomic_bool{false},
                       const VideoCore::DiskResourceLoadCallback& callback = {});

    /// Switches the disk cache at runtime to use a different title ID
    void SwitchDiskCache(u64 title_id, const std::atomic_bool& stop_loading,
                         const VideoCore::DiskResourceLoadCallback& callback);

    /// Marks the cache of the title as being loaded. Returns true when the flag was created.
    bool SetCacheLoadFlag(u64 title_id);

    /// Returns the path of the file that marks the caches of the title as being loaded
    std::string GetLoadFlagPath(u64 title_id) const;

    /// Fusion3DS: returns the path of the file that is there while the known pipelines are built.
    /// It has one byte for each time in a row that the program ended meanwhile, and one for now.
    std::string GetBuildFlagPath(u64 title_id) const;

    /// Builds the rasterizer pipeline layout
    void BuildLayout();

    /// Returns true when the disk data can be used by the current driver
    bool IsCacheValid(std::span<const u8> cache_data) const;

    /// Create pipeline cache directories. Returns true on success.
    bool EnsureDirectories() const;

    /// Returns the Vulkan shader directory
    std::string GetVulkanDir() const;

    /// Returns the pipeline cache storage dir
    std::string GetPipelineCacheDir() const;

    /// Returns the transferable shader dir
    std::string GetTransferableDir() const;

private:
    const Instance& instance;
    Scheduler& scheduler;
    RenderManager& renderpass_cache;
    DescriptorUpdateQueue& update_queue;

    Pica::Shader::Profile profile{};
    vk::UniquePipelineCache driver_pipeline_cache;
    vk::UniquePipelineLayout pipeline_layout;
    std::mutex driver_cache_file_mutex;
    std::chrono::steady_clock::time_point last_driver_cache_save{};
    u32 pipelines_at_last_save{};
    std::size_t num_worker_threads;
    Common::BuildQueue pipeline_queue;
    Common::ThreadWorker shader_workers;
    PipelineInfo current_info{};
    GraphicsPipeline* current_pipeline{};
    std::array<DescriptorHeap, NumDescriptorHeaps> descriptor_heaps;
    std::array<vk::DescriptorSet, NumRasterizerSets> bound_descriptor_sets{};
    std::array<u32, NumDynamicOffsets> offsets{};

    std::array<u64, MAX_SHADER_STAGES> shader_hashes;
    std::array<Shader*, MAX_SHADER_STAGES> current_shaders;

    Shader trivial_vertex_shader;

    u64 current_program_id{0};
    std::vector<std::shared_ptr<ShaderDiskCache>> disk_caches;
    std::shared_ptr<ShaderDiskCache> curr_disk_cache{};

    std::unordered_set<u64> load_flag_titles;
    /// How many of the known pipelines the driver did not have at once
    std::size_t known_pipelines_to_build{};
};

} // namespace Vulkan
