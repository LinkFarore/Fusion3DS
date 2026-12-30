// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/core_timing.h"
#include "core/perf_stats.h"
#include "fusion/gfx/smoother.h"
#include "video_core/gpu.h"
#include "video_core/gpu_impl.h"
#include "video_core/rasterizer_interface.h"

namespace Fusion::Scene {

namespace {

/// How long a refresh may take on average, as a part of what it should. Slower than this for some
/// seconds, the game gets all the time there is.
constexpr double Slow = 1.05;
constexpr u64 Window = 60; ///< In refreshes, like all that follow
constexpr u32 SlowInARow = 3;
constexpr u32 SlowAgain = 2; ///< Soon after a new try. One alone can be a single long refresh.
constexpr u64 Hold = 1800;
constexpr u64 LongestHold = Hold * 8;
/// A game that shows a picture on each refresh is looked at only now and then.
constexpr u64 Unused = 300;
constexpr u64 UnusedHold = 120;
constexpr u64 Look = 20;
/// The first pictures after a beginning can hold what was drawn for others before them.
constexpr u32 Unsure = 2;

} // namespace

Smoother::Smoother(VideoCore::GPU& gpu_) : gpu{gpu_}, last_time{std::chrono::steady_clock::now()} {
    Begin();
}

Smoother::~Smoother() = default;

void Smoother::Begin() {
    recorder = std::make_unique<Recorder>(gpu);
    recorder->SetFrameHandler(
        [this](std::shared_ptr<const Frame> frame) { OnFrame(std::move(frame)); });
    began = refresh;
    pictures = 0;
}

void Smoother::Rest(u64 refreshes) {
    recorder.reset();
    last.reset();
    waiting = 0;
    rests_until = refresh + refreshes;
}

void Smoother::Watch() {
    if (refresh % Window == 0) {
        const auto now = std::chrono::steady_clock::now();
        const std::chrono::duration<double> passed = now - std::exchange(last_time, now);
        // A game that is to run faster than normal is not slow while it runs at normal speed. 0 is
        // no limit.
        const double frame_limit = Settings::GetFrameLimit();
        const double limit = frame_limit == 0 ? 100.0 : std::min(frame_limit, 100.0);
        // All refreshes together, as the work for the pictures in between falls into one of them. A
        // single long one, such as when a game loads something, says nothing.
        const double part = passed.count() * SCREEN_REFRESH_RATE * limit / 100.0 / Window;
        slow = part > Slow ? slow + 1 : 0;
    }

    if (!recorder) {
        if (refresh >= rests_until && slow == 0) {
            Begin();
        }
        return;
    }
    if (slow >= (hold_for != 0 && refresh - began <= Hold ? SlowAgain : SlowInARow)) {
        hold_for = refresh - began > Hold ? Hold : std::clamp(hold_for * 2, Hold, LongestHold);
        LOG_INFO(Render, "The game is slow, no pictures in between for {} refreshes", hold_for);
        Rest(hold_for);
    } else if (refresh - last_use > Unused && refresh - began > Look) {
        Rest(UnusedHold);
    }
}

void Smoother::OnFrame(std::shared_ptr<const Frame> frame) {
    const auto older = std::exchange(last, frame);
    const u64 refreshes = refresh - std::exchange(last_refresh, refresh);
    waiting = 0;
    ++pictures;
    if (!older || refreshes < 2 || refreshes > MaxBetween + 1 || frame->draws.empty()) {
        return;
    }
    last_use = refresh;
    if (pictures <= Unsure || !StepsToRepeat(*frame)) {
        return;
    }
    const auto matches = recorder->Match(*older, *frame);
    if (matches.cut) {
        return;
    }
    auto& rasterizer = *gpu.impl->rasterizer;
    const auto& picture = frame->steps.back().transfer;
    const u32 between = static_cast<u32>(refreshes) - 1;
    const u32 first = (set ^ 1) * (MaxBetween + 1);
    if (!rasterizer.KeepPicture(first + between, picture)) {
        return;
    }
    for (u32 i = 0; i < between; ++i) {
        recorder->DrawBetween(*older, *frame, matches,
                              static_cast<float>(i + 1) / static_cast<float>(refreshes));
        rasterizer.KeepPicture(first + i, picture);
    }
    // The game may go on with anything it drew, so everything has to be as it left it.
    recorder->DrawBetween(*older, *frame, matches, 1.0f);
    set ^= 1;
    waiting = between + 1;
    next = 0;
}

void Smoother::OnRefresh(PAddr shown) {
    ++refresh;
    Watch();
    // A picture of the game's that stays is shown from memory after a while, where the processor
    // may have changed it.
    constexpr u64 KeptFor = 8;
    if (waiting == 0 || !Holds(last->steps.back().transfer, shown) ||
        (next > 0 && refresh - shown_since > KeptFor)) {
        gpu.impl->rasterizer->ShowPicture(std::nullopt);
        return;
    }
    if (next == 0) {
        shown_since = refresh;
    }
    const u32 index = std::min(next, waiting - 1);
    if (next < waiting) {
        Core::PerfStats::game_frames_updated = true;
        ++next;
    }
    gpu.impl->rasterizer->ShowPicture(set * (MaxBetween + 1) + index);
}

} // namespace Fusion::Scene
