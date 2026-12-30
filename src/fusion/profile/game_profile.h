// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "common/common_types.h"

// How a game is set, as one small text that players save, send and post. It says how the game looks
// and what helps it to run, and nothing about the device, the player or the game's own data. The
// same for the computer and Android.
//
//     Fusion3DS game profile
//     format = 1
//     game = 00040000000EC300
//     title = The Legend of Zelda: A Link Between Worlds
//     name = Steam Deck
//     note = Runs at full speed
//     made with = 0.4.0
//     layout_option = overlay
//     smooth_motion = on
//
// Everything in it can come from a stranger. Only the settings of Fields() are read from it, and
// only values that they can have.
namespace Fusion::Profile {

/// The end of the name of a file, without the dot
constexpr std::string_view Extension = "fusionprofile";

constexpr std::size_t MaxFileSize = 64 * 1024;
constexpr std::size_t MaxNameLength = 60;  ///< In characters
constexpr std::size_t MaxNoteLength = 300; ///< In characters

enum class Group : u32 {
    Screens,
    Look,
    Effects,
    Running,
    /// Depends on the device, so the player is asked for it apart from the rest
    Resolution,
};

/// A setting that a profile can have. Its values are words or numbers that are the same on every
/// system, unlike the numbers in the files of the settings.
struct Field {
    std::string_view key; ///< As in Settings::Keys
    Group group;
    /// The value as in a profile, from the one in a file of the settings. Empty if it cannot be in
    /// a profile.
    std::string (*from_stored)(std::string_view stored);
    /// The other way. Empty if this system cannot have the value.
    std::string (*to_stored)(std::string_view value);
    /// What is used now, as in a profile. The game's own if its settings are loaded.
    std::string (*get)();
    /// Sets it for the game whose settings are loaded, and only for it.
    void (*set)(std::string_view value);
};

std::span<const Field> Fields();
const Field* FindField(std::string_view key);

struct Value {
    const Field* field;
    std::string text;

    bool operator==(const Value&) const = default;
};

struct Profile {
    u64 game = 0;
    std::string title; ///< Of the game
    std::string name;  ///< Chosen by the player who made it
    std::string note;  ///< The same
    std::string made_with;
    std::vector<Value> values;

    bool operator==(const Profile&) const = default;
};

/// The values that are used now, so load the settings of the game first.
std::vector<Value> CurrentValues();

std::string ToText(const Profile& profile);

enum class Problem {
    None,
    NoProfile, ///< Something else, or cut off
    Newer,     ///< A later version of Fusion3DS is needed to read it
    Empty,     ///< Nothing in it that this version knows
};

struct Found {
    Problem problem = Problem::NoProfile;
    Profile profile;
    /// Settings that this version or this system does not have, or with a value that they cannot
    /// have. The rest of the profile can be used.
    u32 skipped = 0;
};

/// Reads a profile. There may be other text before it, as after copying a whole message.
Found Parse(std::string_view text);

enum class Fit {
    Same,
    OtherRegion, ///< Has the same title
    OtherGame,
};

Fit FitOf(const Profile& profile, u64 game, std::string_view title);

/// A name for the file, without characters that some systems do not allow
std::string FileNameFor(const Profile& profile);

/// For taking a profile back: keeps the game's file of settings as it is now, next to it. `name`
/// is that of the file without ".ini". Returns whether it worked, also if there is no such file.
bool KeepOldSettings(const std::string& name);
bool HasOldSettings(const std::string& name);
/// Load the settings again afterwards.
bool BringBackOldSettings(const std::string& name);

} // namespace Fusion::Profile
