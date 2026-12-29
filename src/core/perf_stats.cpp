// Copyright 2017-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <chrono>
#include <iterator>
#include <mutex>
#include <numeric>
#include <sstream>
#include <thread>
#include <fmt/chrono.h>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/logging/log.h"
#include "common/settings.h"
#include "core/core_timing.h"
#include "core/perf_stats.h"
#include "fusion/gfx/readbacks.h"
#include "video_core/gpu.h"

using namespace std::chrono_literals;
using DoubleSecs = std::chrono::duration<double, std::chrono::seconds::period>;
using std::chrono::duration_cast;
using std::chrono::microseconds;

constexpr double FRAME_LENGTH = 1.0 / SCREEN_REFRESH_RATE;
// Purposefully ignore the first five frames, as there's a significant amount of overhead in
// booting that we shouldn't account for
constexpr std::size_t IgnoreFrames = 5;

namespace Core {

bool PerfStats::game_frames_updated = true;
std::atomic<u32> PerfStats::pipelines_made = 0;
std::atomic<u64> PerfStats::pipeline_time_us = 0;
std::atomic<u64> PerfStats::pipeline_wait_us = 0;
std::atomic<u32> PerfStats::pipeline_waits = 0;
std::atomic<u32> PerfStats::processor_draws = 0;
std::atomic<u64> PerfStats::processor_draw_time_us = 0;
std::atomic<u64> PerfStats::present_time_ns = 0;
std::atomic<u32> PerfStats::presents_timed = 0;

PerfStats::PerfStats(u64 title_id) : title_id(title_id) {}

PerfStats::~PerfStats() {
    if (!Settings::values.record_frame_times || title_id == 0) {
        return;
    }

    const std::time_t t = std::time(nullptr);
    std::ostringstream stream;
    std::copy(perf_history.begin() + IgnoreFrames, perf_history.begin() + current_index,
              std::ostream_iterator<double>(stream, "\n"));
    const std::string& path = FileUtil::GetUserPath(FileUtil::UserPath::LogDir);
    // %F Date format expanded is "%Y-%m-%d"
    const std::string filename =
        fmt::format("{}/{:%F-%H-%M}_{:016X}.csv", path, *std::localtime(&t), title_id);
    FileUtil::IOFile file(filename, "w");
    file.WriteString(stream.str());
}

void PerfStats::BeginSVCProcessing() {
    start_svc_time = Clock::now();
}

void PerfStats::EndSVCProcessing() {
    const auto svc_time = Clock::now() - start_svc_time;
    accumulated_svc_time += svc_time;
    svc_time_in_code += svc_time;
    sums.svc += svc_time;
}

void PerfStats::BeginCodeExecution() {
    svc_time_in_code = Clock::duration::zero();
    start_code_time = Clock::now();
}

void PerfStats::EndCodeExecution() {
    const auto code_time = Clock::now() - start_code_time - svc_time_in_code;
    total_code_time += code_time;
    sums.code += code_time;
}

double PerfStats::GetCodeExecutionTime() const {
    return duration_cast<DoubleSecs>(total_code_time).count();
}

void PerfStats::BeginIPCProcessing() {
    start_ipc_time = Clock::now();
}

void PerfStats::EndIPCProcessing() {
    const auto ipc_time = Clock::now() - start_ipc_time;
    accumulated_ipc_time += ipc_time;
    sums.ipc += ipc_time;
}

void PerfStats::BeginGPUProcessing() {
    start_gpu_time = Clock::now();
}

void PerfStats::EndGPUProcessing() {
    const auto gpu_time = Clock::now() - start_gpu_time;
    accumulated_gpu_time += gpu_time;
    sums.gpu += gpu_time;
}

void PerfStats::StartSwap() {
    start_swap_time = Clock::now();
}

void PerfStats::EndSwap() {
    const auto swap_time = Clock::now() - start_swap_time;
    accumulated_swap_time += swap_time;
    sums.swap += swap_time;
}

void PerfStats::BeginSystemFrame() {
    std::scoped_lock lock{object_mutex};

    frame_begin = Clock::now();
}

void PerfStats::EndSystemFrame() {
    std::scoped_lock lock{object_mutex};

    auto frame_end = Clock::now();
    const auto frame_time = frame_end - frame_begin;
    if (current_index < perf_history.size()) {
        perf_history[current_index++] =
            std::chrono::duration<double, std::milli>(frame_time).count();
    }
    accumulated_frametime += frame_time;
    last_system_frame_time = frame_time;
    system_frames += 1;

    // TODO: Track previous frame times in a less stupid way. -OS
    previous_previous_frame_length = previous_frame_length;

    previous_frame_length = frame_end - previous_frame_end;
    previous_frame_end = frame_end;

    LogSpeed(frame_end, frame_time);
}

void PerfStats::ResetSums(Clock::time_point now) {
    sums = {.start = now,
            .present_time_ns = present_time_ns.load(),
            .presents_timed = presents_timed.load(),
            .pipelines = pipelines_made.load(),
            .pipeline_time_us = pipeline_time_us.load(),
            .pipeline_wait_us = pipeline_wait_us.load(),
            .pipeline_waits = pipeline_waits.load(),
            .processor_draws = processor_draws.load(),
            .processor_draw_time_us = processor_draw_time_us.load()};
    static_cast<void>(Fusion::Readbacks::Take(0));
}

void PerfStats::LogSpeed(Clock::time_point now, Clock::duration frame_time) {
    // The emulation was paused, or has just started.
    if (previous_frame_length > 2s || current_index <= IgnoreFrames) {
        ResetSums(now);
        return;
    }

    sums.frame += frame_time;
    sums.longest = std::max(sums.longest, frame_time);
    sums.slow_frames += duration_cast<DoubleSecs>(frame_time).count() > FRAME_LENGTH ? 1 : 0;
    sums.system_frames += 1;
    const double seconds = duration_cast<DoubleSecs>(now - sums.start).count();
    if (seconds < 10.0) {
        return;
    }
    last_ten_seconds = {.start = sums.start,
                        .end = now,
                        .speed = sums.system_frames * FRAME_LENGTH / seconds,
                        .waited = (pipeline_wait_us.load() - sums.pipeline_wait_us) / 1e6};

    // Goes on beside the rest, and not every renderer can tell it.
    const u32 presents = presents_timed.load() - sums.presents_timed;
    const std::string window =
        presents != 0
            ? fmt::format("window drawn in {:.2f} by the graphics card; ",
                          (present_time_ns.load() - sums.present_time_ns) / 1e6 / presents)
            : "";
    const auto per_frame = [this](Clock::duration time) {
        return std::max(duration_cast<DoubleSecs>(time).count(), 0.0) * 1000.0 /
               sums.system_frames;
    };
    const auto readbacks = Fusion::Readbacks::Take(sums.system_frames);
    const u32 processor = processor_draws.load() - sums.processor_draws;
    const std::string processor_first =
        processor != 0
            ? fmt::format(", {} draws on the processor in {:.1f} ms", processor,
                          (processor_draw_time_us.load() - sums.processor_draw_time_us) / 1e3)
            : "";
    // The times lie inside each other: the GPU's in the IPC's, and that in the kernel calls'.
    // Most waits for a readback are in the GPU's.
    LOG_INFO(Core,
             "Speed {:.0f}%, {:.0f} FPS, {:.1f} ms per refresh (longest {:.0f}, {} of {} too slow): "
             "{}"
             "game code {:.1f}, kernel {:.1f}, services {:.1f}, GPU {:.1f}, display {:.1f}; "
             "{} pipelines made in {} ms, waited {} ms for {}{}; "
             "{:.2f} readbacks per refresh, {:.0f} KiB, {:.2f} ms",
             sums.system_frames * FRAME_LENGTH / seconds * 100.0, sums.game_frames / seconds,
             per_frame(sums.frame), duration_cast<DoubleSecs>(sums.longest).count() * 1000.0,
             sums.slow_frames, sums.system_frames, window, per_frame(sums.code),
             per_frame(sums.svc - sums.ipc), per_frame(sums.ipc - sums.gpu), per_frame(sums.gpu),
             per_frame(sums.swap), pipelines_made.load() - sums.pipelines,
             (pipeline_time_us.load() - sums.pipeline_time_us) / 1000,
             (pipeline_wait_us.load() - sums.pipeline_wait_us) / 1000,
             pipeline_waits.load() - sums.pipeline_waits, processor_first, readbacks.count,
             readbacks.kibibytes, readbacks.milliseconds);
    if (!readbacks.causes.empty()) {
        LOG_INFO(Core, "Readbacks per refresh: {}", readbacks.causes);
    }
    ResetSums(now);
}

void PerfStats::EndGameFrame() {
    std::scoped_lock lock{object_mutex};

    game_frames += 1;
    sums.game_frames += 1;
    total_game_frames += 1;
    PerfStats::game_frames_updated = true;
}

double PerfStats::GetMeanFrametime() const {
    std::scoped_lock lock{object_mutex};

    if (current_index <= IgnoreFrames) {
        return 0;
    }

    const double sum = std::accumulate(perf_history.begin() + IgnoreFrames,
                                       perf_history.begin() + current_index, 0.0);
    return sum / static_cast<double>(current_index - IgnoreFrames);
}

PerfStats::Clock::duration PerfStats::GetLastSystemFrameTime() const {
    std::scoped_lock lock{object_mutex};
    return last_system_frame_time;
}

u64 PerfStats::GetGameFrameCount() const {
    std::scoped_lock lock{object_mutex};
    return total_game_frames;
}

PerfStats::Results PerfStats::GetAndResetStats(microseconds current_system_time_us) {
    std::scoped_lock lock{object_mutex};

    const auto now = Clock::now();
    // Walltime elapsed since stats were reset
    const auto interval = duration_cast<DoubleSecs>(now - reset_point).count();

    const auto system_us_per_second = (current_system_time_us - reset_point_system_us) / interval;

    last_stats.system_fps = static_cast<double>(system_frames) / interval;
    last_stats.game_fps = static_cast<double>(game_frames) / interval;
    last_stats.time_vblank_interval =
        system_frames ? (duration_cast<DoubleSecs>(accumulated_frametime).count() /
                         static_cast<double>(system_frames))
                      : 0;
    last_stats.time_hle_svc =
        system_frames
            ? (duration_cast<DoubleSecs>(accumulated_svc_time - accumulated_ipc_time).count() /
               static_cast<double>(system_frames))
            : 0;
    last_stats.time_hle_ipc =
        system_frames
            ? (duration_cast<DoubleSecs>(accumulated_ipc_time - accumulated_gpu_time).count() /
               static_cast<double>(system_frames))
            : 0;
    last_stats.time_gpu = system_frames ? (duration_cast<DoubleSecs>(accumulated_gpu_time).count() /
                                           static_cast<double>(system_frames))
                                        : 0;
    last_stats.time_swap = system_frames
                               ? (duration_cast<DoubleSecs>(accumulated_swap_time).count() /
                                  static_cast<double>(system_frames))
                               : 0;

    last_stats.time_remaining =
        system_frames ? (duration_cast<DoubleSecs>((accumulated_frametime - accumulated_svc_time) -
                                                   accumulated_swap_time)
                             .count() /
                         static_cast<double>(system_frames))
                      : 0;
    last_stats.emulation_speed = system_us_per_second.count() / 1'000'000.0;
    last_stats.artic_transmitted = static_cast<double>(artic_transmitted) / interval;
    last_stats.artic_events.raw = artic_events.raw | prev_artic_event.raw;

    ResetCounters(now, current_system_time_us);

    return last_stats;
}

void PerfStats::ResetCounters(Clock::time_point now, microseconds system_time_us) {
    reset_point = now;
    reset_point_system_us = system_time_us;
    accumulated_frametime = Clock::duration::zero();
    system_frames = 0;
    accumulated_svc_time = Clock::duration::zero();
    accumulated_ipc_time = Clock::duration::zero();
    accumulated_gpu_time = Clock::duration::zero();
    accumulated_swap_time = Clock::duration::zero();
    game_frames = 0;
    artic_transmitted = 0;
    prev_artic_event.raw &= artic_events.raw;
}

void PerfStats::Restart(microseconds system_time_us) {
    std::scoped_lock lock{object_mutex};

    const auto now = Clock::now();
    ResetCounters(now, system_time_us);
    previous_frame_end = now;
    frame_begin = now;
    ResetSums(now);
}

PerfStats::Results PerfStats::GetLastStats() {
    std::scoped_lock lock{object_mutex};

    return last_stats;
}

PerfStats::TenSeconds PerfStats::GetLastTenSeconds() const {
    std::scoped_lock lock{object_mutex};

    return last_ten_seconds;
}

double PerfStats::GetLastFrameTimeScale() const {
    std::scoped_lock lock{object_mutex};

    return duration_cast<DoubleSecs>(previous_frame_length).count() / FRAME_LENGTH;
}

double PerfStats::GetStableFrameTimeScale() const {
    std::scoped_lock lock{object_mutex};

    const double stable_previous_frame_length =
        (duration_cast<DoubleSecs>(previous_frame_length).count() +
         duration_cast<DoubleSecs>(previous_previous_frame_length).count()) /
        2;
    return stable_previous_frame_length / FRAME_LENGTH;
}

void FrameLimiter::WaitForFrameAdvance() {
    if (wait_callback) {
        // Let the callback wait in short steps, checking for the frame advance in between
        constexpr auto check_interval = std::chrono::milliseconds(2);
        while (!frame_advance_event.IsSet()) {
            wait_callback(std::chrono::steady_clock::now() + check_interval);
        }
    }
    frame_advance_event.Wait();
    frame_advance_event.Reset();
}

void FrameLimiter::SetWaitCallback(WaitCallback callback) {
    wait_callback = std::move(callback);
}

void FrameLimiter::WaitOnce() {
    if (frame_advancing_enabled) {
        // Frame advancing is enabled: wait on event instead of doing framelimiting
        WaitForFrameAdvance();
    }
}

void FrameLimiter::DoFrameLimiting(microseconds current_system_time_us) {
    if (frame_advancing_enabled) {
        // Frame advancing is enabled: wait on event instead of doing framelimiting
        WaitForFrameAdvance();
        return;
    }

    auto now = Clock::now();
    double sleep_scale = Settings::GetFrameLimit() / 100.0;

    if (Settings::GetFrameLimit() == 0) {
        return;
    }

    // Max lag caused by slow frames. Shouldn't be more than the length of a frame at the current
    // speed percent or it will clamp too much and prevent this from properly limiting to that
    // percent. High values means it'll take longer after a slow frame to recover and start limiting
    const microseconds max_lag_time_us = duration_cast<microseconds>(
        std::chrono::duration<double, std::chrono::microseconds::period>(25ms / sleep_scale));
    frame_limiting_delta_err += duration_cast<microseconds>(
        std::chrono::duration<double, std::chrono::microseconds::period>(
            (current_system_time_us - previous_system_time_us) / sleep_scale));
    frame_limiting_delta_err -= duration_cast<microseconds>(now - previous_walltime);
    frame_limiting_delta_err =
        std::clamp(frame_limiting_delta_err, -max_lag_time_us, max_lag_time_us);

    if (frame_limiting_delta_err > microseconds::zero()) {
        if (wait_callback) {
            wait_callback(std::chrono::steady_clock::now() + frame_limiting_delta_err);
        } else {
            std::this_thread::sleep_for(frame_limiting_delta_err);
        }
        auto now_after_sleep = Clock::now();
        frame_limiting_delta_err -= duration_cast<microseconds>(now_after_sleep - now);
        now = now_after_sleep;
    }

    previous_system_time_us = current_system_time_us;
    previous_walltime = now;
}

bool FrameLimiter::IsFrameAdvancing() const {
    return frame_advancing_enabled;
}

void FrameLimiter::SetFrameAdvancing(bool value) {
    const bool was_enabled = frame_advancing_enabled.exchange(value);
    if (was_enabled && !value) {
        // Set the event to let emulation continue
        frame_advance_event.Set();
    }
}

void FrameLimiter::AdvanceFrame() {
    frame_advance_event.Set();
}

} // namespace Core
