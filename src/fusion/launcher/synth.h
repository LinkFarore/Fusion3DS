// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include "fusion/launcher/sound.h"

namespace Fusion::Launcher {

/// The sounds of the themes that come with Fusion3DS. They are made here, not recorded.
enum class SoundStyle {
    Soft, ///< The plain colours
    Aero,
    Vaporwave,
    Wood,
    Stone,
    Cybercore,
    Metalheart,
};

/// Makes the effects and the music of a style. `key` moves the music and the effects that have a
/// pitch by semitones (-6 to 6), so that each colour sounds a little different. Takes up to about a
/// second, so call it on another thread.
SoundBank MakeSounds(SoundStyle style, int key = 0);

} // namespace Fusion::Launcher
