// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include "common/common_types.h"
#include "video_core/renderer_vulkan/vk_common.h"

namespace Vulkan {

class Instance;
class Scheduler;

/// Fusion3DS: measures how long the graphics card takes to draw the console's screens into the
/// window, for the line about the speed in the log. Never waits for the card: a time is read when
/// its place is needed again, and left out if the card is not done by then.
class PresentTimer {
public:
    explicit PresentTimer(const Instance& instance, Scheduler& scheduler);
    ~PresentTimer();

    /// Before and after the drawing, both outside of a render pass.
    void Begin();
    void End();

private:
    static constexpr u32 Places = 16;

    const Instance& instance;
    Scheduler& scheduler;
    vk::UniqueQueryPool pool; ///< None if the card has no clock
    u64 valid_bits = 0;       ///< Of its clock, which starts again at 0 after them
    double period = 0;        ///< Nanoseconds for each of its steps
    /// When the work of each place is done, or 0 if it was not used
    std::array<u64, Places> ticks{};
    u32 place = 0;
    bool is_measuring = false;
};

} // namespace Vulkan
