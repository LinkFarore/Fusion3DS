// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include "core/perf_stats.h"
#include "fusion/gfx/smoother.h"
#include "video_core/gpu.h"
#include "video_core/gpu_impl.h"
#include "video_core/rasterizer_interface.h"

namespace Fusion::Scene {

Smoother::Smoother(VideoCore::GPU& gpu_) : gpu{gpu_}, recorder{gpu_} {
    recorder.SetFrameHandler(
        [this](std::shared_ptr<const Frame> frame) { OnFrame(std::move(frame)); });
}

void Smoother::OnFrame(std::shared_ptr<const Frame> frame) {
    const auto older = std::exchange(last, frame);
    const u64 refreshes = refresh - std::exchange(last_refresh, refresh);
    waiting = 0;
    if (!older || refreshes < 2 || refreshes > MaxBetween + 1 || frame->draws.empty()) {
        return;
    }
    if (!StepsToRepeat(*frame)) {
        return;
    }
    const auto matches = recorder.Match(*older, *frame);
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
        recorder.DrawBetween(*older, *frame, matches,
                             static_cast<float>(i + 1) / static_cast<float>(refreshes));
        rasterizer.KeepPicture(first + i, picture);
    }
    // The game may go on with anything it drew, so everything has to be as it left it.
    recorder.DrawBetween(*older, *frame, matches, 1.0f);
    set ^= 1;
    waiting = between + 1;
    next = 0;
}

void Smoother::OnRefresh(PAddr shown) {
    ++refresh;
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
