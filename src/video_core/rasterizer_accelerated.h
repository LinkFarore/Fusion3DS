// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <optional>
#include <vector>
#include "common/vector_math.h"
#include "fusion/gfx/sun.h"
#include "video_core/rasterizer_interface.h"
#include "video_core/shader/generator/pica_fs_config.h"
#include "video_core/shader/generator/shader_uniforms.h"

namespace Memory {
class MemorySystem;
}

namespace Pica {
class PicaCore;
}

namespace VideoCore {

class RasterizerAccelerated : public RasterizerInterface {
public:
    explicit RasterizerAccelerated(Memory::MemorySystem& memory, Pica::PicaCore& pica);
    virtual ~RasterizerAccelerated() = default;

    void AddTriangle(const Pica::OutputVertex& v0, const Pica::OutputVertex& v1,
                     const Pica::OutputVertex& v2) override;
    void DrawMesh(std::span<const Pica::OutputVertex> vertices,
                  std::span<const std::array<u32, 3>> triangles) override;

    void SetWidescreen(float scale, float edge) override;
    void SetShadowCaster(const std::optional<Fusion::ShadowCaster>& to) override {
        shadow_caster = to;
    }

#ifdef ENABLE_FREECAM
    void SetFreeCam(const std::array<f32, 16>& matrix, bool skip_2d) override;
#endif

protected:
    /// Fusion3DS: their shaders are about to be replaced.
    void DropAllShadows() {
        for (u32 scene = 0; scene < Fusion::ShadowScenes; ++scene) {
            DropShadows(scene);
        }
    }

    /// Fusion3DS: whether the shader of the last draw leaves out what is transparent
    bool HasAlphaTest() const;
    /// Fusion3DS: calls `use` with registers that make a shader do so.
    template <typename Use>
    void WithAlphaTest(Use&& use) {
        auto& test = regs.framebuffer.output_merger.alpha_test;
        const auto before = test;
        test.enable.Assign(1);
        test.func.Assign(Pica::FramebufferRegs::CompareFunc::GreaterThanOrEqual);
        use();
        test = before;
    }
    /// Fusion3DS: the uniforms for the last draw's shaders to draw into a shadow map. The depth is
    /// scale * z + offset, where z is as the vertex shader gives it.
    Pica::Shader::Generator::VSUniformData ShadowVertexUniforms() const;
    Pica::Shader::Generator::FSUniformData ShadowFragmentUniforms(float scale, float offset) const;

    /// Sync vertex and framgent uniforms from PICA registers
    void SyncDrawUniforms();

protected:
    /// Structure that the hardware rendered vertices are composed of
    struct HardwareVertex {
        HardwareVertex() = default;
        HardwareVertex(const Pica::OutputVertex& v, bool flip_quaternion);

        Common::Vec4f position;
        Common::Vec4f color;
        Common::Vec2f tex_coord0;
        Common::Vec2f tex_coord1;
        Common::Vec2f tex_coord2;
        float tex_coord0_w;
        Common::Vec4f normquat;
        Common::Vec3f view;
    };

    struct VertexArrayInfo {
        u32 vs_input_index_min;
        u32 vs_input_index_max;
        u32 vs_input_size;

        bool Invalid() const {
            return vs_input_index_min == 0 && vs_input_index_max == 0 && vs_input_size == 0;
        }
    };

    /// Retrieve the range and the size of the input vertex
    VertexArrayInfo AnalyzeVertexArray(bool is_indexed, u32 stride_alignment = 1);

protected:
    Memory::MemorySystem& memory;
    Pica::PicaCore& pica;
    Pica::RegsInternal& regs;
    std::vector<HardwareVertex> vertex_batch;
    std::vector<u32> index_batch; ///< Empty if each vertex is used once
    std::optional<Fusion::ShadowCaster> shadow_caster;
    Pica::Shader::UserConfig user_config{};
    Pica::Shader::Generator::VSUniformData vs_data{};
    Pica::Shader::Generator::FSUniformData fs_data{};
    bool vs_data_dirty = true;
    bool fs_data_dirty = true;
};

} // namespace VideoCore
