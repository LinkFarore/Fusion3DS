// Copyright 2022-2025 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include "video_core/rasterizer_accelerated.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/renderer_opengl/gl_shader_manager.h"
#include "video_core/renderer_opengl/gl_state.h"
#include "video_core/renderer_opengl/gl_stream_buffer.h"
#include "video_core/renderer_opengl/gl_texture_runtime.h"

namespace VideoCore {
class RendererBase;
}

namespace VideoCore {
class CustomTexManager;
}

namespace Pica {
struct DisplayTransferConfig;
struct MemoryFillConfig;
struct FramebufferConfig;
} // namespace Pica

namespace OpenGL {

struct ScreenInfo;

class Driver;
class ShaderProgramManager;

class RasterizerOpenGL : public VideoCore::RasterizerAccelerated {
public:
    explicit RasterizerOpenGL(Memory::MemorySystem& memory, Pica::PicaCore& pica,
                              VideoCore::CustomTexManager& custom_tex_manager,
                              VideoCore::RendererBase& renderer, Driver& driver);
    ~RasterizerOpenGL() override;

    void TickFrame();
    void LoadDefaultDiskResources(const std::atomic_bool& stop_loading,
                                  const VideoCore::DiskResourceLoadCallback& callback) override;
    void SwitchDiskResources(u64 title_id) override;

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

private:
    /// Syncs pipeline state from PICA registers
    void SyncDrawState();

    /// Syncs and uploads the lighting, fog and proctex LUTs
    void SyncAndUploadLUTs();
    void SyncAndUploadLUTsLF();

    /// Syncs all enabled PICA texture units
    void SyncTextureUnits(const Framebuffer* framebuffer);

    /// Binds the PICA shadow cube required for shadow mapping
    void BindShadowCube(const Pica::TexturingRegs::FullTextureConfig& texture);

    /// Binds a texture cube to texture unit 0
    void BindTextureCube(const Pica::TexturingRegs::FullTextureConfig& texture);

    /// Makes a temporary copy of the framebuffer if a feedback loop is detected
    bool IsFeedbackLoop(u32 texture_index, const Framebuffer* framebuffer, Surface& surface);

    /// Unbinds all special texture unit 0 texture configurations
    void UnbindSpecial();

    /// Binds the custom material referenced by surface if it exists.
    void BindMaterial(u32 texture_index, Surface& surface);

    /// Upload the uniform blocks to the uniform buffer object
    void UploadUniforms(bool accelerate_draw);

    /// Generic draw function for DrawTriangles and AccelerateDrawBatch
    bool Draw(bool accelerate, bool is_indexed);

    /// Internal implementation for AccelerateDrawBatch
    bool AccelerateDrawBatchInternal(bool is_indexed);

    /// Setup vertex array for AccelerateDrawBatch
    void SetupVertexArray(u8* array_ptr, GLintptr buffer_offset, GLuint vs_input_index_min,
                          GLuint vs_input_index_max);

    /// Fusion3DS: keeps what was just drawn, as it throws a shadow
    void KeepShadowCaster(const Fusion::ShadowCaster& caster);
    /// The same for vertices that are not the game's own, but in `vertex_batch`
    void KeepSoftwareCaster(const Fusion::ShadowCaster& caster, GLintptr offset, GLsizei vertices,
                            GLintptr index_offset);

    /// Fusion3DS: draws what was kept as the sun sees it. Returns nullptr if there is nothing.
    struct ShadowMap;
    ShadowMap* DrawShadowMap(u32 scene, const Fusion::ShadowRows& rows);

    /// Setup vertex shader for AccelerateDrawBatch
    bool SetupVertexShader();

    /// Setup geometry shader for AccelerateDrawBatch
    bool SetupGeometryShader();

private:
    Driver& driver;
    OpenGLState state;
    Frontend::EmuWindow& render_window;
    std::vector<std::shared_ptr<ShaderProgramManager>> shader_managers;
    std::shared_ptr<ShaderProgramManager> curr_shader_manager{};
    TextureRuntime runtime;
    RasterizerCache res_cache;

    OGLVertexArray sw_vao; // VAO for software shader draw
    OGLVertexArray hw_vao; // VAO for hardware shader / accelerate draw
    std::array<bool, 16> hw_vao_enabled_attributes{};

    OGLStreamBuffer vertex_buffer;
    OGLStreamBuffer uniform_buffer;
    OGLStreamBuffer index_buffer;
    OGLStreamBuffer texture_buffer;
    OGLStreamBuffer texture_lf_buffer;
    GLint uniform_buffer_alignment;
    std::size_t uniform_size_aligned_vs_pica;
    std::size_t uniform_size_aligned_vs;
    std::size_t uniform_size_aligned_fs;

    OGLTexture texture_buffer_lut_lf;
    OGLTexture texture_buffer_lut_rg;
    OGLTexture texture_buffer_lut_rgba;
    bool emulate_minmax_blend{};

    /// Fusion3DS: how the last accelerated draw was made
    struct VertexAttribute {
        GLint size;
        GLenum type;
        GLsizei stride;
        GLintptr offset;
    };
    struct DrawCall {
        GLenum primitive_mode;
        GLsizei count;
        GLenum index_type; ///< 0 if there are no indices
        GLintptr index_offset;
        GLuint index_min;
        GLuint index_max;
        std::array<bool, 16> has_array;
        std::array<VertexAttribute, 16> arrays;
        std::array<std::array<float, 4>, 16> constants; ///< Of attributes without an array
    };
    void RecordDraw(const DrawCall& call);
    DrawCall last_draw{};
    GLintptr vs_pica_offset{};
    GLintptr vs_offset{};
    GLintptr fs_offset{};

    /// Fusion3DS: what the sun sees, see fusion/gfx/sun.h
    struct ShadowMap {
        ShadowMap(TextureRuntime& runtime, u32 size);

        Surface surface;
        Framebuffer framebuffer;
        OGLVertexArray vertex_array;
        std::array<bool, 16> has_array{};
    };
    /// The second is for the setting "Lighter Effects". Each is made when it is needed.
    std::array<std::unique_ptr<ShadowMap>, 2> shadow_maps;

    /// Fusion3DS: a draw that throws a shadow. Its vertices and uniforms are still in the buffers.
    struct ShadowDraw {
        DrawCall call;
        ShaderProgramManager::Shaders shaders;
        OpenGLState state;
        GLintptr vs_pica_offset;
        bool has_holes;
        bool is_round;
        u32 vertex_uniforms;   ///< Which of those in the scene it has
        u32 fragment_uniforms; ///< The same if it has holes
    };
    struct ShadowScene {
        bool is_whole = false; ///< Nothing of it is missing
        std::array<u64, 3> turns{};
        u64 frame = 0;
        std::vector<ShadowDraw> draws;
        std::vector<Pica::Shader::Generator::VSUniformData> vertex_uniforms;
        std::vector<Pica::Shader::Generator::FSUniformData> fragment_uniforms;
    };
    std::array<u64, 3> BufferTurns() const {
        return {vertex_buffer.Turn(), index_buffer.Turn(), uniform_buffer.Turn()};
    }
    std::array<ShadowScene, Fusion::ShadowScenes> shadow_scenes;
    u64 frame = 0;
};

} // namespace OpenGL
