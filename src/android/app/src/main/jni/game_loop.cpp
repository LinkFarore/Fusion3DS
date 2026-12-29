// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <utility>
#include "common/scope_exit.h"
#include "common/settings.h"
#include "jni/game_loop.h"

namespace {

using Status = GameLoop::Status;

/// Nothing is heard as long as this is there.
class Quiet {
public:
    Quiet() {
        Settings::values.volume = 0;
    }
    ~Quiet() {
        Settings::values.volume = volume;
    }

private:
    const float volume = Settings::values.volume.GetValue();
};

bool GoesOnAfter(Status result, const GameLoop::Page& page) {
    return result == Status::Success ||
           (result != Status::ShutdownRequested && page.show_error(result));
}

} // Anonymous namespace

Status GameLoop::Run(Core::System& system, const Page& page) {
    while (!runs.stop) {
        const bool goes_on = runs.pause ? Pause(system, page) : GoesOnAfter(system.RunLoop(), page);
        if (!goes_on) {
            return Status::ShutdownRequested;
        }
    }

    // The player may close the game right after asking for a save state.
    if (system.IsSaveWaiting()) {
        const Quiet quiet;
        FinishSave(system, page, [] { return false; });
    }
    return Status::Success;
}

bool GameLoop::Pause(Core::System& system, const Page& page) {
    {
        const Quiet quiet;
        const auto is_over = [this] { return !runs.pause || runs.stop; };
        std::unique_lock lock{mutex};
        while (true) {
            // A state that is to be loaded does not wake it up: the renderer would be made anew,
            // and the screen stayed black. Who asks for that also ends the pause.
            cv.wait(lock, [&] { return is_over() || look_is_new || system.IsSaveWaiting(); });
            if (is_over()) {
                break;
            }
            const bool redraws = std::exchange(look_is_new, false);
            lock.unlock();
            if (!FinishSave(system, page, is_over)) {
                return false;
            }
            if (redraws) {
                page.redraw();
            }
            lock.lock();
        }
    }
    page.after_pause();
    return true;
}

bool GameLoop::FinishSave(Core::System& system, const Page& page,
                          const std::function<bool()>& is_interrupted) {
    if (!system.IsSaveWaiting()) {
        return true;
    }
    // If the game is not reading or writing files just now, the first call writes the state and
    // does nothing else. Otherwise the game goes on until then, for five seconds at the most.
    page.wait_for_window(false);
    SCOPE_EXIT({ page.wait_for_window(!runs.stop); });
    while (system.IsSaveWaiting() && !is_interrupted()) {
        if (!GoesOnAfter(system.RunLoop(), page)) {
            return false;
        }
    }
    return true;
}

void GameLoop::Wake() {
    // With the lock, the thread cannot be between its look at them and its sleep.
    { std::scoped_lock lock{mutex}; }
    cv.notify_all();
}

void GameLoop::WakeForLook() {
    {
        std::scoped_lock lock{mutex};
        look_is_new = true;
    }
    cv.notify_all();
}
