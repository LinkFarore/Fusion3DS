// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <array>
#include <string>
#include "common/logging/log.h"
#include "video_core/renderer_opengl/gl_resource_manager.h"
#include "video_core/renderer_opengl/gl_screen_look.h"
#include "video_core/renderer_opengl/gl_state.h"

#include "video_core/host_shaders/full_screen_triangle_vert.h"
#include "video_core/host_shaders/opengl_present_vert.h"
#include "video_core/host_shaders/screen_look_frag.h"
#include "video_core/host_shaders/screen_shrink_frag.h"

namespace OpenGL {

namespace {

using namespace Fusion::Look;

constexpr u32 MaxLevels = 5;
/// The rasterizer uses the bindings before it.
constexpr GLuint LookBlockBinding = 3;

OGLSampler MakeSampler(GLenum min_filter) {
    OGLSampler sampler;
    sampler.Create();
    glSamplerParameteri(sampler.handle, GL_TEXTURE_MIN_FILTER, min_filter);
    glSamplerParameteri(sampler.handle, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glSamplerParameteri(sampler.handle, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glSamplerParameteri(sampler.handle, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    return sampler;
}

bool IsLinked(const OGLProgram& program) {
    GLint result = GL_FALSE;
    if (program.handle != 0) {
        glGetProgramiv(program.handle, GL_LINK_STATUS, &result);
    }
    return result == GL_TRUE;
}

/// A screen with one pixel for each pixel of the console, and smaller levels of it
struct SmallPicture {
    Cells cells{};
    OGLTexture texture;
    std::array<OGLFramebuffer, MaxLevels> framebuffers;
    bool is_done = false;

    bool Create(Cells cells_) {
        cells = cells_;
        texture.Release();
        texture.Create();

        // The state is where it was afterwards. While the game is paused, it is that of its last
        // drawing, whose texture may have been a cube map.
        OpenGLState state = OpenGLState::GetCurState();
        const OpenGLState before = state;
        state.texture_units[0].texture_2d = texture.handle;
        state.texture_units[0].target = GL_TEXTURE_2D;
        state.Apply();
        glActiveTexture(GL_TEXTURE0);
        glTexStorage2D(GL_TEXTURE_2D, MaxLevels, GL_RGBA8, cells.width, cells.height);

        bool is_complete = true;
        for (u32 level = 0; level < MaxLevels; ++level) {
            framebuffers[level].Release();
            framebuffers[level].Create();
            state.draw.draw_framebuffer = framebuffers[level].handle;
            state.Apply();
            glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D,
                                   texture.handle, level);
            is_complete &= glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
        }
        before.Apply();
        return is_complete;
    }
};

} // Anonymous namespace

struct LookDrawer::Parts {
    /// Returns what went wrong, or an empty text.
    std::string Create() {
        look_program.SetDebugName("screen_look");
        look_program.Create(HostShaders::OPENGL_PRESENT_VERT, HostShaders::SCREEN_LOOK_FRAG);
        shrink_program.SetDebugName("screen_shrink");
        shrink_program.Create(HostShaders::FULL_SCREEN_TRIANGLE_VERT,
                              HostShaders::SCREEN_SHRINK_FRAG);
        if (!IsLinked(look_program) || !IsLinked(shrink_program)) {
            return "a shader did not compile";
        }
        matrix_location = glGetUniformLocation(look_program.handle, "modelview_matrix");
        linear_sampler = MakeSampler(GL_LINEAR);
        small_sampler = MakeSampler(GL_LINEAR_MIPMAP_LINEAR);
        no_vertices.Create();
        block_buffer.Create();
        for (u32 i = 0; i < small.size(); ++i) {
            if (!small[i].Create(CellsOf(i == 2))) {
                return "a small picture cannot be drawn into";
            }
        }
        return {};
    }

    OGLProgram look_program;
    OGLProgram shrink_program;
    GLuint matrix_location{};
    OGLSampler linear_sampler;
    OGLSampler small_sampler;
    OGLVertexArray no_vertices;
    OGLBuffer block_buffer;
    std::array<SmallPicture, 3> small;
};

LookDrawer::LookDrawer() {
    SetDriverFailed(false);
}

LookDrawer::~LookDrawer() = default;

bool LookDrawer::Update() {
    const bool was_on = is_on;
    const bool is_new = Take(look);
    is_on = !IsOff(look) && !has_failed;
    if (!is_on) {
        return was_on;
    }

    std::string problem;
    if (!parts) {
        parts = std::make_unique<Parts>();
        problem = parts->Create();
    }
    for (u32 i = 0; i < parts->small.size() && problem.empty(); ++i) {
        SmallPicture& small = parts->small[i];
        small.is_done = false;
        const Cells cells = CellsOf(i == 2);
        // Another widescreen setting
        if ((small.cells.width != cells.width || small.cells.height != cells.height) &&
            !small.Create(cells)) {
            problem = "a small picture cannot be drawn into";
        }
    }
    if (!problem.empty()) {
        LOG_ERROR(Render_OpenGL, "The look of the screen stays off, the driver cannot draw it: {}",
                  problem);
        has_failed = true;
        SetDriverFailed(true);
        is_on = false;
        parts.reset();
        return was_on;
    }
    return is_new;
}

void LookDrawer::Shrink(u32 screen_id, GLuint screen, const Common::Rectangle<f32>& texcoords,
                        const OpenGLState& state) {
    SmallPicture& small = parts->small[screen_id];
    const u32 count = LevelsNeeded(look);
    if (count == 0 || small.is_done) {
        return;
    }
    small.is_done = true;

    OpenGLState drawing = state;
    drawing.draw.shader_program = parts->shrink_program.handle;
    drawing.draw.vertex_array = parts->no_vertices.handle;
    drawing.texture_units[0].sampler = parts->linear_sampler.handle;
    for (u32 level = 0; level < count; ++level) {
        const Cells size = LevelSize(small.cells, level);
        const ShrinkBlock block = level == 0 ? MakeShrinkBlock(texcoords, small.cells)
                                             : MakeShrinkBlock(small.cells, level);
        drawing.draw.draw_framebuffer = small.framebuffers[level].handle;
        drawing.texture_units[0].texture_2d = level == 0 ? screen : small.texture.handle;
        drawing.Apply();
        if (level != 0) {
            // A level is drawn while the one before is read, so only that one may be visible.
            glActiveTexture(GL_TEXTURE0);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, level - 1);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, level - 1);
        }
        glViewport(0, 0, size.width, size.height);
        glUniform2fv(2, 1, block.origin.data());
        glUniform2fv(3, 1, block.along.data());
        glUniform2fv(4, 1, block.down.data());
        glUniform2fv(5, 1, block.size.data());
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    drawing.texture_units[0].texture_2d = small.texture.handle;
    drawing.Apply();
    glActiveTexture(GL_TEXTURE0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, count - 1);
}

GLuint LookDrawer::Program() const {
    return parts->look_program.handle;
}

GLuint LookDrawer::MatrixLocation() const {
    return parts->matrix_location;
}

void LookDrawer::Bind(u32 screen_id, const Common::Rectangle<f32>& texcoords, f32 width, f32 height,
                      OpenGLState& state) {
    const SmallPicture& small = parts->small[screen_id];
    const LookBlock block = MakeLookBlock(look, {small.cells, texcoords, width, height});
    glBindBufferBase(GL_UNIFORM_BUFFER, LookBlockBinding, parts->block_buffer.handle);
    glBufferData(GL_UNIFORM_BUFFER, sizeof(block), &block, GL_STREAM_DRAW);
    // That changed the general binding too, which the state keeps track of.
    glBindBuffer(GL_UNIFORM_BUFFER, OpenGLState::GetCurState().draw.uniform_buffer);

    state.texture_units[1].texture_2d = small.texture.handle;
    state.texture_units[1].sampler = parts->small_sampler.handle;
}

} // namespace OpenGL
