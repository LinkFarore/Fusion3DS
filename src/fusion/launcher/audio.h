// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <memory>
#include "common/common_types.h"
#include "fusion/launcher/sound.h"

namespace Fusion::Launcher {

/// Plays the sounds and the music of the home screen on the audio device chosen in the settings.
/// All functions are called from the same thread.
class AudioPlayer {
public:
    AudioPlayer();
    ~AudioPlayer();

    AudioPlayer(const AudioPlayer&) = delete;
    AudioPlayer& operator=(const AudioPlayer&) = delete;

    /// Changes to another theme. Music that plays fades out while the new one fades in.
    void SetSounds(SoundBank bank);

    void Play(Effect effect);

    /// 0 to 1. At 0 nothing is mixed, and with both at 0 the device is not opened.
    void SetVolumes(float music, float effects);

    /// Opens the device and fades the music in, from where it was.
    void Start();

    /// Fades out and gives the device back. Returns at once, unless `now` is set.
    void Stop(bool now = false);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

} // namespace Fusion::Launcher
