// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include "common/logging/log.h"
#include "core/perf_stats.h"
#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_present_timer.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"

namespace Vulkan {

PresentTimer::PresentTimer(const Instance& instance_, Scheduler& scheduler_)
    : instance{instance_}, scheduler{scheduler_} {
#if !defined(ANDROID) && !defined(__APPLE__) && !defined(HAVE_LIBRETRO)
    // Phones and Macs draw in tiles, where asking for the time may cost some.
    const auto card = instance.GetPhysicalDevice();
    const u32 bits =
        card.getQueueFamilyProperties()[instance.GetGraphicsQueueFamilyIndex()].timestampValidBits;
    if (bits == 0) {
        return;
    }
    valid_bits = ~u64{0} >> (64 - bits);
    period = card.getProperties().limits.timestampPeriod;
    try {
        pool = instance.GetDevice().createQueryPoolUnique({
            .queryType = vk::QueryType::eTimestamp,
            .queryCount = Places * 2,
        });
    } catch (const vk::SystemError& error) {
        LOG_WARNING(Render_Vulkan, "The time for the display is not measured: {}", error.what());
    }
#endif
}

PresentTimer::~PresentTimer() = default;

void PresentTimer::Begin() {
    is_measuring = false;
    if (!pool) {
        return;
    }
    if (ticks[place] != 0) {
        if (!scheduler.IsFree(ticks[place])) {
            return;
        }
        std::array<u64, 2> times{};
        const vk::Result result = instance.GetDevice().getQueryPoolResults(
            *pool, place * 2, 2, sizeof(times), times.data(), sizeof(u64),
            vk::QueryResultFlagBits::e64);
        if (result == vk::Result::eSuccess) {
            const u64 steps = (times[1] - times[0]) & valid_bits;
            Core::PerfStats::AddPresentTime(static_cast<u64>(static_cast<double>(steps) * period));
        }
        ticks[place] = 0;
    }
    is_measuring = true;
    scheduler.Record([pool = *pool, first = place * 2](vk::CommandBuffer cmdbuf) {
        cmdbuf.resetQueryPool(pool, first, 2);
        // When all that came before is done
        cmdbuf.writeTimestamp(vk::PipelineStageFlagBits::eBottomOfPipe, pool, first);
    });
}

void PresentTimer::End() {
    if (!is_measuring) {
        return;
    }
    scheduler.Record([pool = *pool, second = place * 2 + 1](vk::CommandBuffer cmdbuf) {
        cmdbuf.writeTimestamp(vk::PipelineStageFlagBits::eBottomOfPipe, pool, second);
    });
    ticks[place] = scheduler.CurrentTick();
    place = (place + 1) % Places;
}

} // namespace Vulkan
