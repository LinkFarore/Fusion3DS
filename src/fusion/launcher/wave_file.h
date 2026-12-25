// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <optional>
#include <span>
#include "fusion/launcher/sound.h"

namespace Fusion::Launcher {

/// Decodes a 3DS sound, CWAV (short) or CSTM (streamed music). PCM8, PCM16, DSP-ADPCM and
/// IMA-ADPCM. More than two channels: the first two are kept. Never reads outside `data`, whatever
/// it holds.
std::optional<Sound> DecodeWave(std::span<const u8> data);

} // namespace Fusion::Launcher
