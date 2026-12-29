// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <iosfwd>
#include <string>
#include "common/common_types.h"

namespace Fusion::Headless {

/**
 * Input that a script presses at set frames, so that every run of a test plays the same way.
 *
 * Each line of a script is one of:
 *   <frame> press <button> [frames]        hold a button (default 4 frames)
 *   <frame> stick <x> <y> [frames]         hold the circle pad, each axis from -1 to 1
 *   <frame> touch <x> <y> [frames]         hold the stylus, in bottom screen pixels
 * Lines that start with # are ignored.
 */
class ScriptedInput {
public:
    /// Makes the script the only source of input. Call before the core is loaded, each time.
    static void Install();

    /// Reads a script from a file. Returns an empty string, or what is wrong with it.
    static std::string Load(const std::string& path);

    /// The same for a script that is there already.
    static std::string Read(std::istream& script);

    /// Moves to a frame, pressing and releasing whatever the script says.
    static void SetFrame(u64 frame);
};

} // namespace Fusion::Headless
