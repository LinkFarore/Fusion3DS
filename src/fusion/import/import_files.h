// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>
#include "common/common_types.h"
#include "fusion/import/import_folder.h"
#include "fusion/import/import_settings.h"

/// What planning and copying have in common. Only for the files of this folder and of ../update.
namespace Fusion::Import {

/// At the end of the name of what is not finished yet
constexpr std::string_view PartSuffix = ".f3ds-part";
/// Before the date, in the name of a save that was put aside
constexpr std::string_view AsideMark = ".before-";
constexpr std::string_view ConfigFile = "qt-config.ini";
constexpr std::string_view PlayTimeFile = "play_time.bin";
/// Deeper than any folder of a console. Stops at links that lead in a circle.
constexpr std::size_t MaxDepth = 64;

Reason ReasonOf(const std::error_code& error, bool writing);
std::error_code FromErrno(int code);

/// Only the letters A to Z
std::string Lower(std::string text);
std::filesystem::path WithSuffix(const std::filesystem::path& path, std::string_view suffix);

/// A folder to begin with. All paths come from these, so that all of them can be long.
std::filesystem::path Root(const std::filesystem::path& path);
Folders Rooted(const Folders& folders);

bool IsFolder(const std::filesystem::path& path);
/// Also if it is a link that leads nowhere
bool IsThere(const std::filesystem::path& path);
bool IsLink(const std::filesystem::path& path);
/// What systems put into folders by themselves, and what we have not finished
bool IsJunk(const std::filesystem::path& name);
/// Whether a path of ours is in one of their folders, whatever links lead there. Some drives do not
/// tell what a link leads to, then it is `if_unknown`.
bool IsInside(const std::filesystem::path& path, const Folders& theirs, bool if_unknown = true);
/// Whether a file is anywhere in it. A file counts too, and what cannot be looked into.
bool HasFiles(const std::filesystem::path& path);

struct FoundFile {
    std::filesystem::path relative;
    u64 bytes = 0;
    std::filesystem::file_time_type time{};
    bool operator==(const FoundFile&) const = default;
};

/// What to do with the things in a folder. All can be empty. Those that return a bool can stop.
struct Visitor {
    std::function<bool(const FoundFile&)> file;
    /// Before what is in it
    std::function<bool(const std::filesystem::path& relative)> folder;
    std::function<void(const std::filesystem::path&, Reason, int)> problem;
};

/// Goes through all that is in a folder. Links count as what they lead to. Returns false if it was
/// stopped.
bool Walk(const std::filesystem::path& folder, const Visitor& visitor);

/// All files in a folder, in order. A file is a list of one. `complete` becomes false if there is
/// something that cannot be looked into.
std::vector<FoundFile> ListFiles(const std::filesystem::path& path, bool* complete = nullptr);
/// Whether two folders or files hold the same bytes under the same names. Counts more than `most`
/// bytes, and what cannot be read, as different.
bool AreAlike(const std::filesystem::path& a, const std::filesystem::path& b, u64 most);

/// Removes folders that hold nothing but such folders. Fails if there is anything else.
bool RemoveEmptyFolders(const std::filesystem::path& folder);
/// create_directories() of some systems does not know paths with a long prefix.
bool MakeFolders(const std::filesystem::path& folder, std::error_code& error);
/// Moves a file or folder. Virus scanners on Windows can hold a new one for a moment.
bool Move(const std::filesystem::path& from, const std::filesystem::path& to,
          std::error_code& error);
/// Writes what the system still holds back of the names in a folder.
void SyncFolder(const std::filesystem::path& folder);

/// A file of the C library, without a buffer of its own
class File {
public:
    File(const std::filesystem::path& path, bool write);
    ~File();
    File(const File&) = delete;
    File& operator=(const File&) = delete;

    explicit operator bool() const {
        return error == 0;
    }
    int Error() const {
        return error;
    }

    /// From the start of the file, below 2 GiB
    bool Seek(u64 position);
    std::size_t Read(std::vector<u8>& buffer);
    bool Write(const void* data, std::size_t bytes);
    /// Waits until it is on the drive.
    bool Sync();
    bool Close();

private:
    std::FILE* file = nullptr;
    int error = 0;
};

/// Holds back a second copy of this program that wants to do the same in the same folder. Ends by
/// itself if the program is killed.
class Lock {
public:
    explicit Lock(const std::filesystem::path& path);
    ~Lock();
    Lock(const Lock&) = delete;
    Lock& operator=(const Lock&) = delete;

    /// Whether somebody else has it
    bool IsBusy() const {
        return is_busy;
    }

private:
    bool is_busy = false;
#ifdef _WIN32
    void* handle;
#else
    std::filesystem::path path;
    int handle;
#endif
};

/// The contents of a small file, or nothing.
std::optional<std::string> ReadText(const std::filesystem::path& path, int* code = nullptr);
/// Writes a small file in one step: whoever reads it gets the old or the new one.
std::error_code WriteText(const std::filesystem::path& path, std::string_view text);
Ini ReadIni(const std::filesystem::path& path);

/// Nothing if it is not that many digits
std::optional<u64> ParseHex(std::string_view text, std::size_t digits);

/// How long each title was played, in seconds
using PlayTimes = std::map<u64, u64>;
PlayTimes ParsePlayTimes(std::string_view data);
std::string WritePlayTimes(const PlayTimes& times);
/// Adds the games that are missing in ours. The larger number counts, so that doing it twice
/// changes nothing. Returns whether there was anything to add.
bool AddPlayTimes(PlayTimes& ours, const PlayTimes& theirs);

} // namespace Fusion::Import
