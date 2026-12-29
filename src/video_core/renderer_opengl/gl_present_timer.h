// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <glad/glad.h>
#include "common/common_types.h"

namespace OpenGL {

/// Fusion3DS: measures how long the graphics card takes to draw the console's screens for the
/// window, for the line about the speed in the log. Never waits for the card: a time is read when
/// its place is needed again, and left out if the card is not done by then.
class PresentTimer {
public:
    /// OpenGL ES has no clock for this.
    explicit PresentTimer(bool is_gles);
    ~PresentTimer();

    /// Before and after the drawing
    void Begin();
    void End();

private:
    static constexpr u32 Places = 16;

    std::array<GLuint, Places * 2> queries{};
    std::array<bool, Places> is_used{};
    u32 place = 0;
    bool has_clock = false;
    bool is_measuring = false;
};

} // namespace OpenGL
