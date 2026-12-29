// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <chrono>
#include "fusion/presets/slow_game.h"

namespace Fusion::Presets {

namespace {

using Seconds = std::chrono::duration<double>;

constexpr Seconds AtFirst{60.0};
constexpr double SlowBelow = 0.9;
constexpr int SlowInARow = 3;
/// With less than this left after the waits for shaders, a sum says nothing about the game.
constexpr Seconds LeastTime{5.0};

} // Anonymous namespace

SlowGame::SlowGame(Clock::time_point now) : counts_from{now} {}

void SlowGame::Restart(Clock::time_point now) {
    Skip(now);
    played = {};
}

void SlowGame::Skip(Clock::time_point now) {
    counts_from = now;
    slow = 0;
}

std::optional<double> SlowGame::Add(const Core::PerfStats::TenSeconds& last, double limit,
                                    Clock::time_point now) {
    if (limit > 0.0 && limit < 100.0) {
        Skip(now);
    }
    if (asked || last.end == last_end) {
        return std::nullopt;
    }
    // A gap is a pause that nobody told of, or a sum that was missed
    if (last.start != last_end) {
        slow = 0;
    }
    last_end = last.end;
    if (last.start < counts_from) {
        return std::nullopt;
    }
    const Seconds length = last.end - last.start;
    if (played < AtFirst) {
        played += length;
        return std::nullopt;
    }
    const Seconds left = length - Seconds{last.waited};
    const double speed = left < LeastTime ? 1.0 : last.speed * (length / left);
    if (speed >= SlowBelow) {
        slow = 0;
        return std::nullopt;
    }
    slow_speeds = slow == 0 ? speed : slow_speeds + speed;
    if (++slow < SlowInARow) {
        return std::nullopt;
    }
    asked = true;
    return slow_speeds / SlowInARow;
}

} // namespace Fusion::Presets
