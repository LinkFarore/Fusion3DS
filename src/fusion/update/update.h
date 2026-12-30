// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include "common/common_types.h"

/// Updates the program with one of our releases on GitHub. Windows, Linux and Mac; Android has its
/// own way. See "Updates" in docs/status.md for what is trusted and what happens on a power cut.
namespace Fusion::Update {

enum class System { Windows, Linux, MacApple, MacIntel };

struct Release {
    std::string version; ///< The tag, such as 0.4.0
    std::string file;    ///< Name of the file for this system
    std::string url;     ///< Empty if it cannot be fetched safely, then only the page can help
    u64 size{};
    std::string sha256; ///< 64 small hex digits
};

enum class Problem {
    None,
    NoAnswer,  ///< GitHub cannot be reached, or the connection broke off
    TooOften,  ///< GitHub answers one internet connection only 60 times in an hour
    BadAnswer, ///< What came back is not what we expect
    Stopped,   ///< The player pressed Cancel
    WrongFile, ///< The file does not have the size or the checksum
    NoSpace,
    NotOurs,       ///< The program does not come from one of our downloads
    NotWritable,   ///< The folder of the program cannot be changed
    Moved,         ///< macOS runs the program from a hidden read-only copy
    BadPackage,    ///< Something in the package is missing or not allowed
    CannotReplace, ///< A file could not be replaced, everything was put back
    NotBack        ///< Nor could everything be put back. The next Download or start tries it again
};

/// Less than 0 if a is older than b, more than 0 if it is newer, and 0 if they are equal
int CompareVersions(const std::string& a, const std::string& b);

/// The newest release that is newer than `version` and has a file for the system
std::optional<Release> FindNewest(std::string_view list, const std::string& version,
                                  bool include_prereleases, System system);

struct Answer {
    Problem problem{};
    std::optional<Release> release; ///< Nothing if this is the newest version
};
/// Asks GitHub. Takes up to a minute if it does not answer.
Answer Check(const std::string& version, bool include_prereleases);

enum class Kind {
    Folder, ///< Windows
    File,   ///< Linux, the AppImage
    Bundle  ///< Mac
};
struct Place {
    Kind kind{};
    std::filesystem::path root;    ///< The folder, the AppImage, or Fusion3DS.app
    std::filesystem::path program; ///< What is started
};
/// Where this program is, if it can be replaced
std::variant<Place, Problem> FindPlace();

/// Called up to ten times in a second, from the thread that called Download. Returns false to stop.
/// That can take 15 seconds while the server says nothing, and 20 while it cannot be reached.
using Progress = std::function<bool(u64 done, u64 total)>;

Problem Download(const Release& release, const Place& place, const Progress& progress);
/// Puts what Download brought in place. The program that runs goes on running, but has to end soon.
Problem Install(const Release& release, const Place& place);

/// Starts the program at this place. For the very end of main(), when everything is saved.
bool Start(const Place& place);

/// If Start() could not start the new version: brings the old one back. Only a folder can do that.
bool Undo(const Place& place);

/// At the start of the program: goes back if an update was cut off, and removes what is left of
/// one. Does nothing if there is nothing. Can take some seconds while the old program still ends,
/// so call it beside the window's thread.
void CleanUp(const Place& place);

} // namespace Fusion::Update
