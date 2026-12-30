// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <catch2/catch_test_macros.hpp>
#include "fusion/cpu/interpreted_share.h"

using Fusion::Recomp::InterpretedShare;

namespace {

/// Runs that many seconds of the console's processor in small slices. Returns after how many of
/// them the JIT took over, or -1.
int Run(InterpretedShare& share, u64& recompiled, u64& interpreted, int seconds, u64 percent) {
    constexpr u64 Slice = InterpretedShare::Window / 1000;
    for (int i = 0; i < seconds * 1000; ++i) {
        interpreted += Slice * percent / 100;
        recompiled += Slice - Slice * percent / 100;
        if (share.IsTooMuch(recompiled, interpreted)) {
            return i / 1000;
        }
    }
    return -1;
}

} // namespace

TEST_CASE("The JIT takes over only where recompiled code does not pay", "[fusion][cpu]") {
    InterpretedShare share;
    u64 recompiled = 0;
    u64 interpreted = 0;

    SECTION("A game keeps its recompiled code") {
        // The most that a game without mods had, before its modules were recognized, is 8 %.
        REQUIRE(Run(share, recompiled, interpreted, 60, 8) == -1);
        REQUIRE(Run(share, recompiled, interpreted, 60, 19) == -1);
    }
    SECTION("A plugin that does half of the work gets the JIT") {
        const int second = Run(share, recompiled, interpreted, 60, 50);
        REQUIRE(second >= 2);
        REQUIRE(second <= 4);
    }
    SECTION("Long play before does not matter") {
        REQUIRE(Run(share, recompiled, interpreted, 600, 0) == -1);
        const int second = Run(share, recompiled, interpreted, 60, 30);
        REQUIRE(second >= 2);
        REQUIRE(second <= 4);
    }
    SECTION("Neither does a short while of loading") {
        for (int i = 0; i < 20; ++i) {
            REQUIRE(Run(share, recompiled, interpreted, 1, 90) == -1);
            REQUIRE(Run(share, recompiled, interpreted, 3, 0) == -1);
        }
    }
}
