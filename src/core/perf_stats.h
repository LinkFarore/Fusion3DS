// Copyright 2017-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <functional>
#include <mutex>
#include "common/bit_field.h"
#include "common/common_types.h"
#include "common/thread.h"

namespace Core {

/**
 * Class to manage and query performance/timing statistics. All public functions of this class are
 * thread-safe unless stated otherwise.
 */
class PerfStats {
public:
    explicit PerfStats(u64 title_id);
    ~PerfStats();

    using Clock = std::chrono::high_resolution_clock;

    enum class PerfArticEventBits {
        NONE = 0,
        ARTIC_SAVE_DATA = (1 << 0),
        ARTIC_EXT_DATA = (1 << 1),
        ARTIC_BOSS_EXT_DATA = (1 << 2),
        ARTIC_SHARED_EXT_DATA = (1 << 3),
        ARTIC_SYSTEM_SAVE_DATA = (1 << 4),
    };
    union PerfArticEvents {
        u32 raw{};
        BitField<0, 1, u32> artic_save_data;
        BitField<1, 1, u32> artic_ext_data;
        BitField<2, 1, u32> artic_boss_ext_data;
        BitField<3, 1, u32> artic_shared_ext_data;

        void Set(PerfArticEventBits event, bool set) {
            raw = (raw & ~static_cast<u32>(event)) | (set ? static_cast<u32>(event) : 0);
        }
        bool Get(PerfArticEventBits event) {
            return (raw & static_cast<u32>(event)) != 0;
        }
    };

    struct Results {
        /// System FPS (LCD VBlanks) in Hz
        double system_fps;
        /// Game FPS (GSP frame submissions) in Hz
        double game_fps;
        /// Walltime in seconds, between guest vblank events
        double time_vblank_interval;
        // Walltime in seconds of the vblank interval spent in SVC processing, excluding GPU and IPC
        double time_hle_svc;
        // Walltime in seconds of the vblank interval spent in IPC processing, excluding GPU
        double time_hle_ipc;
        // Walltime in seconds of the vblank interval spent in GPU command processing
        double time_gpu;
        // Walltime in seconds of the vblank interval spent in Renderer::SwapBuffers (includes
        // waiting for host GPU to finish)
        double time_swap;
        // Walltime in seconds of the vblank interval spent in other operations
        double time_remaining;
        /// Ratio of walltime / emulated time elapsed
        double emulation_speed;
        /// Artic base bytes per second
        double artic_transmitted = 0;
        /// Artic base events
        PerfArticEvents artic_events{};
    };

    /// Fusion3DS: what a line about the speed in the log was made of
    struct TenSeconds {
        /// The next ones begin where these end, unless there was a pause. Both are 0 if there are
        /// none yet.
        Clock::time_point start{}, end{};
        /// 1.0 is the console's own speed
        double speed = 0.0;
        /// Seconds of them in which the game waited for graphics pipelines
        double waited = 0.0;
    };

    void BeginSVCProcessing();
    void EndSVCProcessing();
    void BeginIPCProcessing();
    void EndIPCProcessing();
    /// Fusion3DS: around running the application's code. The kernel calls it makes are left out.
    void BeginCodeExecution();
    void EndCodeExecution();
    /// Seconds spent in the application's code since it started
    double GetCodeExecutionTime() const;
    void BeginGPUProcessing();
    void EndGPUProcessing();
    void StartSwap();
    void EndSwap();
    void BeginSystemFrame();
    void EndSystemFrame();
    void EndGameFrame();

    Results GetAndResetStats(std::chrono::microseconds current_system_time_us);

    /// Fusion3DS: counts anew from here. For a save state that was loaded: its clock has nothing to
    /// do with the one before, and the time that the load took belongs to no game.
    void Restart(std::chrono::microseconds system_time_us);

    Results GetLastStats();

    /// Fusion3DS: the last whole ten seconds of this game. Resets nothing, so it can be asked at
    /// any time beside GetAndResetStats.
    TenSeconds GetLastTenSeconds() const;

    /**
     * Returns the arithmetic mean of all frametime values stored in the performance history.
     */
    double GetMeanFrametime() const;

    /// Gets the host time spent on the last system frame, without the frame limiter wait.
    Clock::duration GetLastSystemFrameTime() const;

    /// Gets the number of game frames since the emulation started.
    u64 GetGameFrameCount() const;

    /**
     * Gets the ratio between walltime and the emulated time of the previous system frame. This is
     * useful for scaling inputs or outputs moving between the two time domains.
     */
    double GetLastFrameTimeScale() const;

    /**
     * Has the same functionality as GetLastFrameTimeScale, but uses the mean frame time over the
     * last 2 frames rather than only the frame time of the previous frame.
     */
    double GetStableFrameTimeScale() const;

    void AddArticBaseTraffic(u32 bytes) {
        artic_transmitted += bytes;
    }

    void ReportPerfArticEvent(PerfArticEventBits event, bool set) {
        if (set) {
            artic_events.Set(event, set);
            prev_artic_event.Set(event, set);
        } else {
            artic_events.Set(event, set);
        }
    }
    /// Boolean representing whether game_frames has been updated since last time it was presented
    static bool game_frames_updated;
    /// Fusion3DS: graphics pipelines made since the program started, and how long that took. The
    /// first time something is on screen often waits for them.
    static std::atomic<u32> pipelines_made;
    static std::atomic<u64> pipeline_time_us;
    /// Fusion3DS: how long games waited for pipelines that were not ready. Less than the time above
    /// where they are made in the background.
    static std::atomic<u64> pipeline_wait_us;
    static std::atomic<u32> pipeline_waits;
    static void AddPipelineWait(std::chrono::steady_clock::duration time) {
        pipeline_wait_us += std::chrono::duration_cast<std::chrono::microseconds>(time).count();
        ++pipeline_waits;
    }
    /// Fusion3DS: adds a draw whose vertices the processor made while the graphics driver still
    /// made the pipeline, and how long that took. See
    /// video_core/renderer_vulkan/vk_processor_first.h
    static std::atomic<u32> processor_draws;
    static std::atomic<u64> processor_draw_time_us;
    static void AddProcessorDraw(std::chrono::steady_clock::duration time) {
        processor_draw_time_us +=
            std::chrono::duration_cast<std::chrono::microseconds>(time).count();
        ++processor_draws;
    }
    /// Fusion3DS: adds how long the graphics card took to draw the console's screens once for the
    /// window. Not all renderers can tell.
    static void AddPresentTime(u64 nanoseconds) {
        present_time_ns += nanoseconds;
        ++presents_timed;
    }
    static std::atomic<u64> present_time_ns;
    static std::atomic<u32> presents_timed;

private:
    /// Fusion3DS: sums since the last line about the speed in the log
    struct SpeedSums {
        Clock::time_point start = Clock::now();
        Clock::duration frame{}, longest{}, code{}, svc{}, ipc{}, gpu{}, swap{};
        u32 system_frames = 0;
        u32 game_frames = 0;
        u32 slow_frames = 0;
        u64 present_time_ns = 0;
        u32 presents_timed = 0;
        u32 pipelines = 0;
        u64 pipeline_time_us = 0;
        u64 pipeline_wait_us = 0;
        u32 pipeline_waits = 0;
        u32 processor_draws = 0;
        u64 processor_draw_time_us = 0;
    };

    /// Writes where the time went to the log every ten seconds, for faults that players report.
    void LogSpeed(Clock::time_point now, Clock::duration frame_time);
    /// Begins the next ten seconds
    void ResetSums(Clock::time_point now);
    /// Sets the counters to zero that GetAndResetStats sums up
    void ResetCounters(Clock::time_point now, std::chrono::microseconds system_time_us);

    SpeedSums sums;
    TenSeconds last_ten_seconds;

    mutable std::mutex object_mutex;

    /// Title ID for the game that is running. 0 if there is no game running yet
    u64 title_id{0};
    /// Current index for writing to the perf_history array
    std::size_t current_index{0};
    /// Stores an hour of historical frametime data useful for processing and tracking performance
    /// regressions with code changes.
    std::array<double, 216000> perf_history{};

    /// Point when the cumulative counters were reset
    Clock::time_point reset_point = Clock::now();
    /// System time when the cumulative counters were reset
    std::chrono::microseconds reset_point_system_us{0};

    /// Cumulative duration (excluding v-sync/frame-limiting) of frames since last reset
    Clock::duration accumulated_frametime = Clock::duration::zero();
    /// Cumulative number of system frames (LCD VBlanks) presented since last reset
    u32 system_frames = 0;
    /// Cumulative number of game frames (GSP frame submissions) since last reset
    u32 game_frames = 0;
    /// Number of game frames since the emulation started, without resets.
    u64 total_game_frames = 0;
    /// Cumulative number of transmitted artic base traffic
    std::atomic<u32> artic_transmitted = 0;
    // System events that affect performance
    PerfArticEvents artic_events;

    PerfArticEvents prev_artic_event;

    /// Point when the previous system frame ended
    Clock::time_point previous_frame_end = reset_point;
    /// Point when the current system frame began
    Clock::time_point frame_begin = reset_point;
    /// Total visible duration (including frame-limiting, etc.) of the previous system frame
    Clock::duration previous_frame_length = Clock::duration::zero();
    /// Duration of the last system frame, from BeginSystemFrame to EndSystemFrame
    Clock::duration last_system_frame_time = Clock::duration::zero();
    /// Visible duration for the frame prior to previous_frame_length
    Clock::duration previous_previous_frame_length = Clock::duration::zero();

    Clock::time_point start_svc_time = reset_point;
    Clock::duration accumulated_svc_time = Clock::duration::zero();

    Clock::time_point start_code_time = reset_point;
    Clock::duration svc_time_in_code = Clock::duration::zero();
    Clock::duration total_code_time = Clock::duration::zero();

    Clock::time_point start_ipc_time = reset_point;
    Clock::duration accumulated_ipc_time = Clock::duration::zero();

    Clock::time_point start_gpu_time = reset_point;
    Clock::duration accumulated_gpu_time = Clock::duration::zero();

    Clock::time_point start_swap_time = reset_point;
    Clock::duration accumulated_swap_time = Clock::duration::zero();

    /// Last recorded performance statistics.
    Results last_stats;
};

class FrameLimiter {
public:
    using Clock = std::chrono::high_resolution_clock;

    void DoFrameLimiting(std::chrono::microseconds current_system_time_us);

    bool IsFrameAdvancing() const;
    /**
     * Sets whether frame advancing is enabled or not.
     * Note: The frontend must cancel frame advancing before shutting down in order
     *       to resume the emu_thread.
     */
    void SetFrameAdvancing(bool value);
    void AdvanceFrame();
    void WaitOnce();

    using WaitCallback = std::function<void(std::chrono::steady_clock::time_point deadline)>;

    /**
     * Sets a function the emulation thread calls instead of sleeping when the frame limiter
     * blocks (frame limiting sleeps and frame advance waits). It must return at the deadline,
     * and may do work on the emulation thread while waiting.
     */
    void SetWaitCallback(WaitCallback callback);

private:
    void WaitForFrameAdvance();

    WaitCallback wait_callback;

    /// Emulated system time (in microseconds) at the last limiter invocation
    std::chrono::microseconds previous_system_time_us{0};
    /// Walltime at the last limiter invocation
    Clock::time_point previous_walltime = Clock::now();

    /// Accumulated difference between walltime and emulated time
    std::chrono::microseconds frame_limiting_delta_err{0};

    /// Whether to use frame advancing (i.e. frame by frame)
    std::atomic_bool frame_advancing_enabled;

    /// Event to advance the frame when frame advancing is enabled
    Common::Event frame_advance_event;
};

} // namespace Core
