// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <atomic>
#include <mutex>

// Every start of a game gets a number, and whoever pauses or stops says which one is meant. Android
// can destroy a page long after the next game was opened, and a game that is still loading cannot
// be interrupted, so without the number it would hit the wrong game.
//
// At most one start is wanted at a time, the newest. The numbers live as long as the process and
// not as long as a page: Android can take a page away and make it anew while its game goes on.
class GameRuns {
public:
    /// Whatever runs or loads just now
    static constexpr int Any = -1;

    /// Before the thread of a game starts. Returns 1, 2, ... The start before is not wanted any
    /// more.
    int Prepare() {
        std::scoped_lock lock{mutex};
        stop = true;
        pause = false;
        wanted = ++last;
        return wanted;
    }

    /// After loading, on the thread of the game. False if nobody wants it any more. A pause that
    /// came while it was loading stays.
    [[nodiscard]] bool Begin(int run) {
        std::scoped_lock lock{mutex};
        if (run != wanted) {
            return false;
        }
        stop = false;
        return true;
    }

    /// Returns whether that game had begun, so that its thread has to be woken up.
    bool Stop(int run) {
        std::scoped_lock lock{mutex};
        if (!Means(run)) {
            return false;
        }
        wanted = 0;
        pause = false;
        return !stop.exchange(true);
    }

    /// Returns whether that game is there, to be paused or to go on.
    bool SetPaused(int run, bool is_paused) {
        std::scoped_lock lock{mutex};
        if (!Means(run)) {
            return false;
        }
        pause = is_paused;
        return true;
    }

    /// At the very end, on the thread of the game. Returns whether it ended by itself, so that its
    /// page has to be told.
    bool End(int run) {
        std::scoped_lock lock{mutex};
        if (run != wanted) {
            return false;
        }
        wanted = 0;
        stop = true;
        return true;
    }

    /// Whether that game runs, is paused or is being loaded, and nobody has stopped it
    [[nodiscard]] bool IsWanted(int run) const {
        std::scoped_lock lock{mutex};
        return Means(run);
    }

    // For the thread of the game, which looks at them all the time. Only changed above.
    std::atomic<bool> stop{true};
    std::atomic<bool> pause{false};

private:
    bool Means(int run) const {
        return wanted != 0 && (run == Any || run == wanted);
    }

    mutable std::mutex mutex; ///< For the numbers, and for every change of the two above
    int wanted = 0;           ///< 0: none
    int last = 0;
};
