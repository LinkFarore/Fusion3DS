// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include "common/common_types.h"

namespace Pica {
class PicaCore;
}

namespace Fusion {

/**
 * Shows more of a 3D scene at the sides when the top screen's picture is made wider than the 3DS's.
 * The picture is stretched on its way to the window. A scene is drawn narrower by as much, so that
 * it keeps its shape and what was outside the picture comes into it. Menus over a scene are drawn
 * narrower too, without the parts that wait outside the 3DS's picture to slide in. What fills the
 * whole width, like a fade or a background, stays as wide. Some games draw the scene into a texture
 * of another size first and then fill the picture with it; such a texture counts as the picture.
 */
class Widescreen {
public:
    struct Fit {
        float scale = 1.0f; ///< How much narrower the draw has to be, as a factor
        float edge = 0.0f;  ///< Where the draw is cut off at both sides, 0 for nowhere
    };

    enum class Kind {
        Other,
        Scene, ///< Something with depth in the top screen's picture
        Flat,  ///< Something without depth in it, like a menu
    };

    /// How the next draw has to be changed.
    Fit FitFor(Pica::PicaCore& pica, bool is_indexed);

    /// What the draw is that FitFor was called for. Known with widescreen or an effect on.
    Kind LastKind() const {
        return kind;
    }

    /// Called when the picture in `address` was copied somewhere, so it is complete.
    void OnTransfer(PAddr address);

    /// Called on each refresh of the screen.
    void OnRefresh() {
        ++refresh;
    }

private:
    /// A texture that something with depth was drawn into.
    struct Texture {
        PAddr address = 0;
        u64 filled_picture = 0; ///< When it last filled the top screen's picture, 0 for never
    };

    Fit LookAt(Pica::PicaCore& pica, bool is_indexed, float scale);
    bool HasScene(PAddr target) const;
    void AddScene(PAddr target);
    Texture* FindTexture(PAddr address);

    /// Where a scene was drawn since it was last copied.
    std::array<PAddr, 8> scenes{};
    std::size_t next_scene = 0;
    std::array<Texture, 16> textures{};
    std::size_t next_texture = 0;
    u64 refresh = 1;
    u64 last_deep = 0; ///< When something with depth was last drawn
    bool any_deep = false;
    Kind kind = Kind::Other;
};

} // namespace Fusion
