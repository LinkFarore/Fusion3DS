// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "common/common_types.h"
#include "fusion/import/import_settings.h"

/// Brings saves, games, texture packs and settings over from the folder of Azahar, Citra or
/// Lime3DS. That folder is only read. A save is a folder that comes over as a whole or not at all,
/// so files of two saves are never mixed, and what we have ourselves stays.
namespace Fusion::Import {

/// Where one emulator keeps its things.
struct Folders {
    std::filesystem::path user;   ///< load, cheats, sysdata and shaders are in here
    std::filesystem::path config; ///< qt-config.ini and custom
    std::filesystem::path sdmc;
    std::filesystem::path nand;
};

struct Source {
    std::string name; ///< "Azahar", "Citra" or "Lime3DS"
    Folders folders;
    /// A folder for saves that the settings name, but that is not there. A drive may be missing.
    std::string missing;
    bool only_console_missing = false; ///< It is that of the console, and the SD card is there
};

/// Where programs keep their data on this computer. All but `home` can be empty.
struct Places {
    std::filesystem::path home;
    std::filesystem::path roaming; ///< AppData\Roaming on Windows
    std::filesystem::path data;    ///< XDG_DATA_HOME
    std::filesystem::path config;  ///< XDG_CONFIG_HOME
};
Places SystemPlaces();

/// The folders of other emulators that hold something, Azahar's first.
std::vector<Source> FindSources(const Places& places);

/// A folder that the player has chosen: a user folder, or that of a portable copy with "user" in
/// it. Nothing if it is neither.
std::optional<Source> OpenSource(const std::filesystem::path& folder, const Places& places);

/// Whether there is no file in a folder yet, or no folder.
bool IsUnused(const std::filesystem::path& folder);

/// Whether somebody starts Fusion3DS for the first time: there is no user folder, or nothing but a
/// log in it. Ask before anything else is written there.
bool IsNewUser(const Folders& ours);

/// What the player can choose
enum class Section { Saves, Cheats, GameSettings, Console, Packs, Titles };
constexpr std::size_t NumSections = 6;

enum class Kind {
    Save,            ///< Of a game
    ExtraData,       ///< What a game keeps beside its save
    ConsoleSettings, ///< The name, birthday and language of the console
    SystemSave,      ///< Other saves of the console, such as the list of friends
    Miis,            ///< Come over one by one if we have some ourselves
    PlayTime,        ///<
    Cheats,          ///<
    GameSettings,    ///<
    SystemFile,      ///< Titles, tickets and keys of the console
    SdFile,          ///< Homebrew, photos and other things on the SD card
    Textures,        ///<
    Mod,             ///<
    Filter,          ///< For the picture
    Title,           ///< An installed game, update or DLC
};
Section SectionOf(Kind kind);

enum class State {
    New,    ///< We have nothing there, so it can come over
    Kept,   ///< We have our own, which stays
    Same,   ///< Ours is this very save, byte for byte
    Shared, ///< Our folder is the same one
    Done,
    Failed,
};

/// A file or a folder that comes over in one step.
struct Item {
    Kind kind;
    State state = State::New;
    u64 title_id = 0; ///< 0: belongs to no single game
    std::string name; ///< Within the folder it comes from, for lists
    std::filesystem::path from;
    std::filesystem::path to;
    bool whole = false; ///< All of its files or none. Of others, those that can be read
    u64 bytes = 0;
    std::size_t files = 0;
    std::filesystem::file_time_type time{};     ///< When it was changed last
    std::filesystem::file_time_type our_time{}; ///< The same of ours, if we have it

    /// It is new, but we have the other part of the game, its save or its extra data. The parts of
    /// two saves are not mixed, so it comes only together with that one.
    bool is_part = false;

    /// The player wants this in place of ours, which is then put aside
    bool replace = false;
    std::filesystem::path aside; ///< Where ours is after that

    /// Whether `replace` decides about it, and not the section
    bool CanReplace() const {
        return state == State::New
                   ? is_part
                   : state == State::Kept && (kind == Kind::Save || kind == Kind::ExtraData ||
                                              kind == Kind::ConsoleSettings);
    }
};

enum class Reason {
    NoAccess,    ///< Not allowed to read it
    CannotRead,  ///<
    CannotWrite, ///< To our folder
    NoRoom,      ///< The drive is full
    Changed,     ///< While it was copied, so another program is using it
    LinkBroken,  ///< Leads nowhere
    LinkLoops,   ///< Leads back to a folder around it
    NoFile,      ///< A device or the like
};

struct Problem {
    std::string path;
    Reason reason;
    int code = 0; ///< Of the system, or 0
};

struct Plan {
    Source source;
    Folders ours;
    std::vector<Item> items;
    SettingsContents settings;
    std::size_t states = 0;      ///< Save states, which stay behind
    bool ours_has_saves = false; ///< Somebody has played here, whether the same games or others
    bool brings_miis = false;    ///< In whatever item
    std::size_t miis_without_room = 0; ///< A console has 100 at most
    std::vector<Problem> problems;

    /// How many of a kind there are in a state
    std::size_t Count(Kind kind, State state) const;
};

/// Returns false to stop.
using KeepGoing = std::function<bool()>;

/// Which things to look at, by their kind, title and name. Empty: all.
using Wanted = std::function<bool(Kind, u64 title_id, const std::string& name)>;

Plan MakePlan(const Source& source, const Folders& ours, const KeepGoing& keep_going = {},
              const Wanted& wanted = {});

/// The sections that the player has chosen
using Choice = std::array<bool, NumSections>;

struct Space {
    u64 total = 0;
    u64 available = 0;
    bool operator==(const Space&) const = default;
};
using SpaceOf = std::function<std::optional<Space>(const std::filesystem::path&)>;
std::optional<Space> SpaceOnDrive(const std::filesystem::path& folder);

struct Shortage {
    u64 needed = 0;
    u64 available = 0;
};
/// Nothing if everything that is chosen has room.
std::optional<Shortage> FindShortage(const Plan& plan, const Choice& choice,
                                     const SpaceOf& space_of = SpaceOnDrive);

struct Progress {
    u64 done = 0; ///< Bytes, with some more for each file
    u64 total = 0;
    std::size_t item = 0; ///< In the plan
};

struct RunOptions {
    std::function<bool(const Progress&)> progress; ///< Returns false to stop
    SpaceOf space_of = SpaceOnDrive;
    /// For tests: called before each write with the bytes written so far, and returns errno
    std::function<int(u64)> fail_write;
    /// For tests: called before each of the three steps that exchange a save
    std::function<void(int)> before_exchange;
};

struct Outcome {
    bool stopped = false;             ///< By the player
    std::optional<Shortage> shortage; ///< Nothing was started
    bool drive_full = false;          ///< Ended early
    std::vector<Problem> problems;
};

/// Brings over what is chosen, and sets the state of each item. Whenever this ends, also if the
/// program is killed, each save of ours is either as before or the complete new one. After a kill,
/// `Recover` has to be called before anybody looks for saves.
Outcome Run(Plan& plan, const Choice& choice, const RunOptions& options = {});

/// Ends the exchange of a save that was interrupted, and removes what was left half copied. Does
/// nothing otherwise.
void Recover(const std::filesystem::path& our_user_folder);

/// Merges their settings into our file. Returns the lines that were left out because they lead into
/// their folder. The program must have written its own settings before, and read them afterwards.
std::vector<std::string> TakeSettings(const Source& source, const Folders& ours, u32 parts,
                                      std::vector<Problem>& problems);

/// Whether the player has settings of their own in our file.
bool HasOwnSettings(const Folders& ours);

/// The folders that no setting of ours may lead into.
Forbidden ForbiddenFolders(const Source& source);

bool IsSameFolder(const std::filesystem::path& a, const std::filesystem::path& b);

/// For messages, in UTF-8. Never throws.
std::string ToText(const std::filesystem::path& path);
std::filesystem::path FromText(std::string_view text);

/// Paths of any length work on Windows only when they begin with \\?\.
std::wstring WithLongPrefix(std::wstring path);

} // namespace Fusion::Import
