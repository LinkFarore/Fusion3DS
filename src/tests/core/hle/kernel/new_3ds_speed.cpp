// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <catch2/catch_test_macros.hpp>
#include "common/settings.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/process.h"
#include "core/memory.h"

namespace Kernel {

TEST_CASE("Applets leave the speed of a New 3DS to the game", "[core][kernel]") {
    constexpr u64 Game = 0x0004'0000'00F1'0000;
    constexpr u64 HomeMenu = 0x0004'0030'0000'8F02;
    constexpr u64 Keyboard = 0x0004'0030'0000'C002;
    constexpr New3dsHwCapabilities Fast{false, true, New3dsMemoryMode::Legacy};
    constexpr New3dsHwCapabilities Slow{false, false, New3dsMemoryMode::Legacy};

    Core::Timing timing(1, 100);
    Core::System system;
    Memory::MemorySystem memory{system};
    KernelSystem kernel(memory, timing, [] {}, MemoryMode::NewProd, 1);
    const auto start = [&kernel](u64 title_id, const New3dsHwCapabilities& capabilities) {
        kernel.UpdateCPUAndMemoryState(title_id, MemoryMode::Prod, capabilities);
        kernel.CreateProcess(kernel.CreateCodeSet("", title_id));
    };

    const bool is_new_3ds = Settings::values.is_new_3ds.GetValue();
    Settings::values.is_new_3ds = true;

    // Nothing but the HOME Menu, which has a speed of its own
    start(HomeMenu, Slow);
    CHECK_FALSE(kernel.GetRunning804MHz());
    start(HomeMenu, Fast);
    CHECK(kernel.GetRunning804MHz());

    // A keyboard that opens in a game
    start(Game, Fast);
    start(Keyboard, Slow);
    CHECK(kernel.GetRunning804MHz());

    // The next game has a speed of its own again.
    start(Game, Slow);
    CHECK_FALSE(kernel.GetRunning804MHz());
    start(Keyboard, Fast);
    CHECK_FALSE(kernel.GetRunning804MHz());

    // An Old 3DS has only one speed.
    Settings::values.is_new_3ds = false;
    start(Game, Fast);
    CHECK_FALSE(kernel.GetRunning804MHz());

    Settings::values.is_new_3ds = is_new_3ds;
}

} // namespace Kernel
