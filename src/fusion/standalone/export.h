// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "common/common_types.h"
#include "fusion/import/import_folder.h"

/// Makes a folder with one recompiled game that runs by itself: this program under the name of the
/// game, the game, its recompiled code, its update and DLC, and the player's save and settings. It
/// is for the player's own computers, because the whole game is in it.
namespace Fusion::Standalone {

struct Request {
    u64 title_id{};
    std::string name;
    std::filesystem::path game; ///< Its file, also if the game is installed
    /// The numbers of what the game keeps beside its save. That of its title always counts.
    std::vector<u32> extra_data;
    /// 48 x 48 pixels of four bytes, red first. Without it, the program keeps its own icon.
    std::vector<u8> icon;

    Import::Folders ours;
    std::filesystem::path program; ///< The file of this program
    std::filesystem::path library; ///< The recompiled code

    std::filesystem::path folder; ///< Is new or empty, or holds this game from an earlier time
};

enum class Hindrance {
    None,
    NotEmpty,   ///< The folder holds something else
    InsideOurs, ///< The folder is in that of this program or of its saves
    TooLong,    ///< See IsTooLong()
    NoGame,     ///< Its file is not there
    NoCode,     ///< There is no recompiled code
    IsRunning,  ///< The game that was exported before
};
/// Why a folder cannot be made, before anything is written.
Hindrance FindHindrance(const Request& request);

/// Whether the folder holds this game from an earlier time. Its saves and settings stay then.
bool IsThereAlready(const Request& request);

struct Result {
    bool done = false;
    bool stopped = false;
    Hindrance hindrance = Hindrance::None;
    std::optional<Import::Shortage> shortage;
    std::vector<Import::Problem> problems; ///< Also if it is done, for textures and the like
    std::filesystem::path program;         ///< To start the game with
    /// The folder held this game before, and the game does not start until it is exported again
    bool is_incomplete = false;
};

struct Options {
    std::function<bool(u64 done, u64 total)> progress; ///< Returns false to stop
    Import::SpaceOf space_of = Import::SpaceOnDrive;
    std::function<int(u64)> fail_write; ///< For tests, see Import::RunOptions
};

/// If this does not work, a new folder is removed again.
Result Export(const Request& request, const Options& options = {});

/// The name of a game as that of a folder or file. No system has trouble with it.
std::string FileName(std::string_view name);

} // namespace Fusion::Standalone
