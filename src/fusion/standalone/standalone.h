// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include "common/common_types.h"

/// One game in a folder of its own. The program in that folder starts this game, has its name and
/// icon, and ends with it. There is no home screen, no recompiling and no update of the program.
/// Its saves and settings are in the folder "user" beside the program.
namespace Fusion::Standalone {

/// Its presence beside the program is what makes the program start only one game.
inline constexpr char FILE_NAME[] = "standalone.json";

struct Game {
    u64 title_id{};
    std::string name;
    /// UTF-8, and inside of the folder without the path of it, so that the folder can be moved.
    /// Empty if the player has to say where the file is.
    std::string file;

    bool operator==(const Game&) const = default;
};

/// Nothing if the file is not there or is no description of a game.
std::optional<Game> Read(const std::filesystem::path& folder);

bool Write(const std::filesystem::path& folder, const Game& game);

/// Where the file of the game is, or an empty path.
std::filesystem::path FileOf(const std::filesystem::path& folder, const Game& game);

/// The place as it is written down in Game::file
std::string PlaceOf(const std::filesystem::path& folder, const std::filesystem::path& file);

/// Whether the path of the folder leaves no room for those of its saves. Windows allows 260 letters
/// for all of it, and a save alone can need 140 of them. Without this, a game would start as if it
/// had never been played.
bool IsTooLong(const std::filesystem::path& folder);

} // namespace Fusion::Standalone
