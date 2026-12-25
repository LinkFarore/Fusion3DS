// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <memory>
#include "common/common_types.h"
#include "fusion/gfx/scene.h"

namespace Fusion::Scene {

/**
 * Shows pictures between the ones a game makes, so that a game that makes 30 pictures a second
 * moves at the screen's 60. The game itself runs as before. Its pictures show at most one refresh
 * later.
 */
class Smoother {
public:
    explicit Smoother(VideoCore::GPU& gpu);

    /// Called on each refresh of the top screen, before it shows the picture at `address`.
    void OnRefresh(PAddr address);

private:
    /// The most pictures made between two of the game's. Enough for a game at 15 a second.
    static constexpr u32 MaxBetween = 3;

    void OnFrame(std::shared_ptr<const Frame> frame);

    VideoCore::GPU& gpu;
    Recorder recorder;
    std::shared_ptr<const Frame> last;
    u64 refresh = 0;
    u64 last_refresh = 0; ///< When the last picture was made

    /// Pictures that wait to be shown in place of the one `last` made. The last is the game's own.
    u32 waiting = 0;
    u32 next = 0;
    u64 shown_since = 0;
    /// Two sets, because one is still on the screen when the next is made.
    u32 set = 0;
};

} // namespace Fusion::Scene
