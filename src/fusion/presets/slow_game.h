// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <optional>
#include "core/perf_stats.h"

namespace Fusion::Presets {

/// Finds out that a game stays slow, so that the player can be asked once whether to turn the
/// effects off for it. The same for the computer and Android. Make a new one for each game that
/// starts, and use it from one thread only.
///
/// Three slow sums of ten seconds in a row are a slow game. One is slow below 90 % of the speed
/// limit, without the time that the game waited for shaders. The first 60 seconds do not count:
/// they are logos, and much is drawn for the first time.
class SlowGame {
public:
    using Clock = Core::PerfStats::Clock;

    explicit SlowGame(Clock::time_point now = Clock::now());

    /// After a state was loaded, which is like a start. Who was asked is not asked again.
    void Restart(Clock::time_point now = Clock::now());

    /// Something makes the game slow or fast that says nothing about the effects: a pause, fast
    /// forward, a recompile that runs, and what else each system leaves out. Call it again and
    /// again while that lasts. Ten seconds that have a part of it do not count, and the row begins
    /// anew.
    void Skip(Clock::time_point now = Clock::now());

    /// Call it once or twice a second while a game runs, with what PerfStats::GetLastTenSeconds
    /// gives. The same sum counts once. `limit` is the speed limit in percent, 0 for none. Below
    /// 100, nothing counts. Above, it is as with 100: a game at full speed is not slow.
    ///
    /// Returns the speed (1.0 is full) when the player should be asked, which happens once.
    std::optional<double> Add(const Core::PerfStats::TenSeconds& last, double limit,
                              Clock::time_point now = Clock::now());

private:
    /// What begins before this does not count
    Clock::time_point counts_from;
    /// The end of the last sum that was seen
    Clock::time_point last_end{};
    std::chrono::duration<double> played{};
    int slow = 0;
    double slow_speeds = 0.0;
    bool asked = false;
};

} // namespace Fusion::Presets
