// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <chrono>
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
    ~Smoother();

    /// Called on each refresh of the top screen, before it shows the picture at `address`.
    void OnRefresh(PAddr address);

private:
    /// The most pictures made between two of the game's. Enough for a game at 15 a second.
    static constexpr u32 MaxBetween = 3;

    void OnFrame(std::shared_ptr<const Frame> frame);
    void Begin();
    /// Leaves out all of this for some refreshes, also the recording, which takes time, too.
    void Rest(u64 refreshes);
    void Watch();

    VideoCore::GPU& gpu;
    std::unique_ptr<Recorder> recorder; ///< None while it rests
    std::shared_ptr<const Frame> last;
    u64 refresh = 0;
    u64 last_refresh = 0; ///< When the last picture was made

    /// Pictures that wait to be shown in place of the one `last` made. The last is the game's own.
    u32 waiting = 0;
    u32 next = 0;
    u64 shown_since = 0;
    /// Two sets, because one is still on the screen when the next is made.
    u32 set = 0;

    std::chrono::steady_clock::time_point last_time{};
    u32 slow = 0; ///< How many times in a row it was too slow
    u64 began = 0;
    u32 pictures = 0; ///< Since it began
    u64 last_use = 0; ///< When there was something to put pictures between
    u64 rests_until = 0;
    u64 hold_for = 0;
};

} // namespace Fusion::Scene
