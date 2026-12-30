// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include "common/common_types.h"
#include "core/core_timing.h"

namespace Fusion::Recomp {

/**
 * Tells when so much of what a processor runs has no recompiled code that the JIT is faster for
 * all of it. That is so for plugins and for mods that replace what a game does all the time.
 */
class InterpretedShare {
public:
    /// Per cent. In A Link Between Worlds the interpreter takes three times as long as the JIT, and
    /// recompiled code half as long, which breaks even at 18 %. Other games are close to that.
    static constexpr u64 Limit = 20;
    /// A second of the console's processor. Several in a row, because a game may load for a while.
    static constexpr u64 Window = BASE_CLOCK_RATE_ARM11;
    static constexpr u32 Windows = 3;

    /// Takes how much ran in all until now. Returns true once the JIT should take over.
    bool IsTooMuch(u64 recompiled, u64 interpreted) {
        const u64 of_window = interpreted - last_interpreted;
        const u64 total = recompiled - last_recompiled + of_window;
        if (total < Window) {
            return false;
        }
        last_recompiled = recompiled;
        last_interpreted = interpreted;
        in_a_row = of_window * 100 > total * Limit ? in_a_row + 1 : 0;
        return in_a_row >= Windows;
    }

private:
    u64 last_recompiled = 0;
    u64 last_interpreted = 0;
    u32 in_a_row = 0;
};

} // namespace Fusion::Recomp
