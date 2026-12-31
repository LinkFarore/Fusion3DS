// Copyright 2023-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include "common/math_util.h"
#include "video_core/rasterizer_cache/utils.h"
#include "video_core/renderer_opengl/gl_resource_manager.h"
#include "video_core/renderer_opengl/gl_state.h"

namespace VideoCore {
struct Extent;
struct TextureBlit;
struct TextureCopy;
} // namespace VideoCore

namespace Fusion {
struct OcclusionView;
struct ShadowView;
} // namespace Fusion

namespace OpenGL {

class Driver;
class Surface;

class BlitHelper {
public:
    explicit BlitHelper(const Driver& driver);
    ~BlitHelper();

    bool Filter(Surface& surface, const VideoCore::TextureBlit& blit);

    bool ConvertDS24S8ToRGBA8(Surface& source, Surface& dest, const VideoCore::TextureCopy& copy);

    bool ConvertRGBA4ToRGB5A1(Surface& source, Surface& dest, const VideoCore::TextureCopy& copy);

    void ResolveTexture(Surface& surface, u32 level = 0, u32 layer = 0);

    /// Fusion3DS: darkens a scene in color where depth says that little light gets to
    void DrawOcclusion(Surface& color, Surface& depth, Common::Rectangle<u32> rect,
                       const Fusion::OcclusionView& view);

    /// Fusion3DS: puts the shadows of a shadow map on a scene, see fusion/gfx/sun.h
    void DrawShadows(Surface& color, Surface& depth, Surface& map, Common::Rectangle<u32> rect,
                     const Fusion::ShadowView& view);

private:
    void FilterAnime4K(Surface& surface, const VideoCore::TextureBlit& blit);
    void FilterBicubic(Surface& surface, const VideoCore::TextureBlit& blit);
    void FilterScaleForce(Surface& surface, const VideoCore::TextureBlit& blit);
    void FilterXbrz(Surface& surface, const VideoCore::TextureBlit& blit);
    void FilterMMPX(Surface& surface, const VideoCore::TextureBlit& blit);

    /// The shaders of two effects, as the setting "Lighter Effects" asks for
    OGLProgram& Occlusion();
    OGLProgram& Shadows();

    void SetParams(OGLProgram& program, const VideoCore::Extent& src_extent,
                   Common::Rectangle<u32> src_rect);
    void Draw(OGLProgram& program, GLuint dst_tex, GLuint dst_fbo, u32 dst_level,
              Common::Rectangle<u32> dst_rect, bool multisample = false);

private:
    const Driver& driver;
    OGLVertexArray vao;
    OpenGLState state;
    OGLFramebuffer read_fbo;
    OGLFramebuffer draw_fbo;
    OGLSampler linear_sampler;
    OGLSampler nearest_sampler;

    OGLProgram bicubic_program;
    OGLProgram scale_force_program;
    OGLProgram xbrz_program;
    OGLProgram mmpx_program;
    OGLProgram gradient_x_program;
    OGLProgram gradient_y_program;
    OGLProgram refine_program;
    // The second of each is for the setting "Lighter Effects"
    std::array<OGLProgram, 2> occlusion_programs;
    std::array<OGLProgram, 2> shadows_programs;
    OGLProgram d24s8_to_rgba8;
    OGLProgram d24s8_to_rgba8_ms;
    OGLProgram rgba4_to_rgb5a1;
    OGLProgram rgba4_to_rgb5a1_ms;

    OGLTexture temp_tex;
    VideoCore::Extent temp_extent{};
    bool use_texture_view{true};
};

} // namespace OpenGL
