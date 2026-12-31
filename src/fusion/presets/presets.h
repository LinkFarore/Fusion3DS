// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <span>
#include <string>
#include <string_view>
#include "common/common_types.h"
#include "common/settings.h"

// Two ready sets of picture settings for the computer. Original: games look as on a 3DS. Enhanced:
// a higher resolution, smoother motion and models, extra light and shadow. They are these six
// settings and nothing else. The Android app has its own, in Kotlin, with the same effects.
//
// Call all of this from the thread of the windows, as everything that writes settings.
namespace Fusion::Presets {

struct Values {
    u32 resolution; ///< 0 for "Auto (Window Size)"
    bool smooth_motion;
    bool smooth_models;
    Settings::AmbientOcclusion ambient_occlusion;
    Settings::RimLight rim_light;
    Settings::SunShadows sun_shadows;

    bool operator==(const Values&) const = default;
};

enum class Card {
    Unknown,
    Software, ///< No graphics card, the processor does its work
    Integrated,
    Dedicated,
    Apple,
};

/// A graphics card as Vulkan lists it
struct Device {
    std::string name;
    Card card = Card::Unknown;
};

/// The card that OpenGL draws with. `renderer` is its text for GL_RENDERER. On a laptop with two
/// cards that can be either of them, so it is looked for by its name.
Card CardOf(std::string_view renderer, std::span<const Device> devices);

enum class Choice {
    Original,
    Enhanced,
    Own,
};

/// The resolution of Enhanced for a screen with so many pixels. 2 at least.
u32 ScaleFor(u32 width, u32 height, Card card);

Values Original();

/// `now` is the resolution that is set. A higher one stays, and so does "Auto".
Values Enhanced(u32 scale, u32 now);

/// What these values are. Enhanced can have any resolution but 1x.
Choice Current(const Values& values);

/// What is set for all games
Values Global();

/// Sets the values for all games, also while a game with settings of its own runs. That keeps them.
void Apply(const Values& values);

/// For all games. The light and shadow effects do not work with it, so it goes with Enhanced.
/// Returns whether it was on.
bool TurnOffHardwareAntiAliasing();

/// Whether one of the five effects is on in what is used now, so in the game that runs
bool HasEffects();

/// Whether the light and shadow effects are on in the game that runs, and not the lighter ones
bool CanBeLighter();

/// Makes them lighter for the game whose settings are loaded, and only for it. Write the settings
/// of the game afterwards.
void MakeEffectsLighterForThisGame();

/// Turns the five effects off for the game whose settings are loaded, and only for it. The
/// resolution stays. Write the settings of the game afterwards.
void TurnOffEffectsForThisGame();

} // namespace Fusion::Presets
