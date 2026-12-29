// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <memory>
#include <glad/glad.h>
#include "common/math_util.h"
#include "fusion/gfx/screen_look.h"

namespace OpenGL {

class OpenGLState;

/// Fusion3DS: draws the console's screens with a look (see fusion/gfx/screen_look.h). Nothing of it
/// is made before a look is shown for the first time.
class LookDrawer {
public:
    LookDrawer();
    ~LookDrawer();

    /// For each refresh, before anything is drawn. Takes over what a menu chose, and returns true
    /// if the picture is another one because of that.
    bool Update();

    /// Whether there is a look and the driver can draw it
    bool IsOn() const {
        return is_on;
    }

    /// Averages a screen into its small picture, if the look needs that and it was not done since
    /// Update. Afterwards `state` has to be applied again and the viewport to be set.
    void Shrink(u32 screen_id, GLuint screen, const Common::Rectangle<f32>& texcoords,
                const OpenGLState& state);

    /// The program that draws a screen, and where its matrix is. Its vertices and matrix are those
    /// of the usual picture. It has none of the other uniforms.
    GLuint Program() const;
    GLuint MatrixLocation() const;

    /// Binds what else the program needs for a screen: the look's numbers, and in `state` the small
    /// picture as the second texture. The size is that along the console's own width and height,
    /// like w and h in DrawSingleScreen.
    void Bind(u32 screen_id, const Common::Rectangle<f32>& texcoords, f32 width, f32 height,
              OpenGLState& state);

private:
    struct Parts;

    Fusion::Look::ScreenLook look;
    bool is_on = false;
    bool has_failed = false;
    std::unique_ptr<Parts> parts;
};

} // namespace OpenGL
