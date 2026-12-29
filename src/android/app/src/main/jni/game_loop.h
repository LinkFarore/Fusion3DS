// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <condition_variable>
#include <functional>
#include <mutex>
#include "core/core.h"
#include "jni/game_runs.h"

// What the thread of a game does between loading and the end: it runs the game, sleeps while the
// game is paused, and writes the save states that were asked for, also in a pause and after the
// player has closed the game. Knows nothing about Android, so that the tests can run it
// (src/tests/core/ savestate.cpp).
class GameLoop {
public:
    using Status = Core::System::ResultStatus;

    struct Page {
        /// Tells the player about an error, and returns whether the game goes on.
        std::function<bool(Status)> show_error;
        /// The game is paused, and a menu chose another look.
        std::function<void()> redraw;
        std::function<void()> after_pause;
        /// Pictures wait until there is a window to show them. Without that they are left out, and
        /// the game cannot stand still because of them.
        std::function<void(bool)> wait_for_window;
    };

    explicit GameLoop(const GameRuns& runs_) : runs{runs_} {}

    /// Until the game is stopped (Success), or ended by itself or by an error (ShutdownRequested).
    /// Changes of `runs` need a call of Wake().
    Status Run(Core::System& system, const Page& page);

    /// After a stop, a pause, or asking for a save state. From any thread.
    void Wake();

    /// After choosing another look. From any thread.
    void WakeForLook();

private:
    bool Pause(Core::System& system, const Page& page);
    bool FinishSave(Core::System& system, const Page& page,
                    const std::function<bool()>& is_interrupted);

    const GameRuns& runs;
    std::mutex mutex;
    std::condition_variable cv;
    bool look_is_new = false; ///< Guarded by mutex
};
