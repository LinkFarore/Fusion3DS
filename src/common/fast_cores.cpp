// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#ifdef _WIN32
#include <initializer_list>
#include <windows.h>
#endif
#include "common/fast_cores.h"

namespace Common {

void UseFastCores([[maybe_unused]] bool use) {
#ifdef _WIN32
    // Each by itself, because a version of Windows that does not know one refuses both
    static constexpr ULONG EXECUTION_SPEED = 0x1;
    static constexpr ULONG IGNORE_TIMER_RESOLUTION = 0x4;
    ULONG known = 0;
    for (const ULONG throttle : {EXECUTION_SPEED, IGNORE_TIMER_RESOLUTION}) {
        PROCESS_POWER_THROTTLING_STATE state{};
        state.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        // What is named here, but not in the second one, is never done to this program
        state.ControlMask = use ? known | throttle : 0;
        state.StateMask = 0;
        if (SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &state,
                                  sizeof(state))) {
            known = state.ControlMask;
        }
    }
#endif
}

} // namespace Common
