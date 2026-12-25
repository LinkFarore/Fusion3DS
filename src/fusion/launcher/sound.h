// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <cstddef>
#include <memory>
#include <vector>
#include "common/common_types.h"

namespace Fusion::Launcher {

/// A decoded sound: PCM with the channels interleaved.
struct Sound {
    u32 sample_rate = 0;
    u32 channels = 0; ///< 1 or 2
    std::vector<s16> samples;
    bool looped = false;
    u32 loop_start = 0; ///< In frames. A looped sound goes on here after its last frame.

    std::size_t Frames() const {
        return channels == 0 ? 0 : samples.size() / channels;
    }
};

/// The moments that make a sound. The order is that of the sounds in a 3DS theme.
enum class Effect : u32 {
    Cursor,  ///< Another tile is chosen
    Launch,  ///< A game starts
    Open,    ///< A page opens (on the 3DS, a folder)
    Back,    ///< A page closes
    Scroll,  ///< The grid moves by a page
    Frame0,  ///< A background with three pictures shows its first one
    Frame1,  ///< ... its second one
    Frame2,  ///< ... its third one
    Welcome, ///< The theme comes up (on the 3DS, the lid is opened)
    Count,
};

constexpr std::size_t NUM_EFFECTS = static_cast<std::size_t>(Effect::Count);

/// Everything a theme lets one hear. Sounds may be missing.
struct SoundBank {
    std::array<std::shared_ptr<const Sound>, NUM_EFFECTS> effects;
    std::array<float, NUM_EFFECTS> effect_volumes{}; ///< 0 to 1
    std::shared_ptr<const Sound> music;
    float music_volume = 1.0f; ///< 0 to 1
};

} // namespace Fusion::Launcher
