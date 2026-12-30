// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <memory>
#include <string>
#include <unordered_map>
#include "common/common_types.h"

namespace Loader {
class AppLoader;
}

namespace Fusion::Recomp {

class Library;

/// The folder recompiled code is kept in. It is made from the player's own games and never shared.
std::string LibraryDirectory();

/// Puts that folder elsewhere, before any game runs. Android runs no code from the folder with the
/// player's saves. The path ends with a slash.
void SetLibraryDirectory(std::string path);

/// Uses the library at `path` for every title, for tests. An empty path goes back to the folder.
void SetLibraryOverride(std::string path);

/// Whether recompiled code may be used at all. It is on unless a test or the player turns it off.
bool IsEnabled();
void SetEnabled(bool enabled);

/// Whether there is a library to try for a title.
bool HasLibrary(u64 title_id);

/// Whether a title's library comes from an older recompiler. It still runs, but making it again
/// brings what was improved since.
bool IsLibraryOld(u64 title_id);

/// Why the last start of a title had to go without the library that it has
enum class Refusal {
    None,
    /// It is from another version of the game or of Fusion3DS, or cannot be loaded. Making it again
    /// brings it back.
    DoesNotFit,
    /// A mod changes much of the game's code, and libraries are only made from the game itself.
    Mod,
};
Refusal WhyRefused(u64 title_id);

/// Where a title's library is, whether there is one or not.
std::string LibraryPath(u64 title_id);

/// Whether to recompile a title without being asked for this one, when the player wants that for
/// new games: an application that has no library, or one that does not fit any more.
bool CanBeMadeByItself(u64 title_id);

/// From now on a title is only recompiled when the player asks for it, because that did not work or
/// because the player stopped it. A new library ends that.
void LeaveToPlayer(u64 title_id);

/// Deletes a title's library, and leaves it to the player to make it again. Returns false when it
/// is still there, because a game runs on it.
bool DeleteLibrary(u64 title_id);

/// Whether to run a title on its library: it is there, and it was made from the code that is about
/// to run. A game that got an update since would mostly be interpreted, and the JIT is faster.
/// Notes the answer for WhyRefused.
bool ShouldRun(u64 title_id, Loader::AppLoader& loader);

/// Remembers addresses that had no recompiled code, next to the library. The next time the game is
/// recompiled they get code too.
void SaveHints(u64 title_id, const std::unordered_map<u32, u64>& missed);

/// Gets a title's library, shared by all of its CPU cores, or nullptr when it has none.
std::shared_ptr<Library> OpenForTitle(u64 title_id);

} // namespace Fusion::Recomp
