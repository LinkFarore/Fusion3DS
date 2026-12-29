// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cmath>
#include <optional>
#include <jni.h>
#include "common/settings.h"
#include "core/core.h"
#include "fusion/presets/slow_game.h"

namespace {

// Only used on the thread of the app's pages. They live as long as the process: Android can take
// the page of a game away and make it anew while its game goes on.
std::optional<Fusion::Presets::SlowGame> slow_game;
jint watched_run = 0;

} // namespace

extern "C" {

/// `run` is the number of the start, `skip` tells of a pause and the like. Returns the speed in
/// percent when the player should be asked, which happens once for each start, and 0 otherwise.
JNIEXPORT jint JNICALL Java_org_citra_citra_1emu_fusion_SlowGameWatch_check(JNIEnv*, jobject,
                                                                            jint run,
                                                                            jboolean skip) {
    if (!slow_game || watched_run != run) {
        slow_game.emplace();
        watched_run = run;
    }
    // Android sets the other limit for fast forward only
    if (skip || Settings::is_temporary_frame_limit) {
        slow_game->Skip();
        return 0;
    }
    Core::System& system = Core::System::GetInstance();
    const auto powered_on = system.KeepPoweredOn();
    if (!powered_on || !system.perf_stats) {
        // The game or a save state is being loaded. The measuring begins last.
        slow_game->Restart();
        return 0;
    }
    const auto speed = slow_game->Add(system.perf_stats->GetLastTenSeconds(),
                                      Settings::values.frame_limit.GetValue());
    return speed ? std::max(1, static_cast<jint>(std::lround(*speed * 100.0))) : 0;
}

/// The player loads a save state
JNIEXPORT void JNICALL Java_org_citra_citra_1emu_fusion_SlowGameWatch_restart(JNIEnv*, jobject) {
    if (slow_game) {
        slow_game->Restart();
    }
}

} // extern "C"
