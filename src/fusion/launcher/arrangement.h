// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include "common/common_types.h"

namespace Fusion::Launcher {

/// The own order of the player and the folders that games are in.
///
/// A game is known by its path. If nothing is there any more, a new file with the same program id
/// takes its place, as long as there is only one that fits, or a copy that has the same name and
/// that the player has not put anywhere. Games that are missing keep their places until they come
/// back.
class Arrangement {
public:
    static constexpr int VERSION = 1; ///< Of the file
    static constexpr int GRID = 0;    ///< Where things are that are in no folder

    struct GameFile {
        std::string path; ///< UTF-8
        u64 program_id = 0;
    };

    /// A thing in the grid. Folders have numbers above 0, which hold until the next start. Games
    /// are places in the list that Update() got.
    struct Entry {
        int folder = 0;
        int game = -1;

        bool operator==(const Entry&) const = default;
    };

    enum class ReadResult {
        Good,
        Newer,   ///< Written by a later version. What is known of it has been read.
        Damaged, ///< Nothing has been read
    };

    /// Takes over the contents of a file.
    ReadResult Read(std::string_view text);
    std::string Write() const;

    /// Tells which games are there. All others are missing from now on, and new ones go to the end,
    /// in the order in which `order` names them. While the list is still being read (`complete` is
    /// false), games that are not known yet only stand at the end for now. A path that is in the
    /// list twice counts once. Returns whether there is something new to write.
    bool Update(std::vector<GameFile> files, std::span<const int> order, bool complete);

    /// What the grid shows, in the own order. Missing games are not part of it.
    std::vector<Entry> Grid() const;
    std::vector<int> GamesIn(int folder) const;
    int MissingIn(int folder) const;

    bool HasFolder(int folder) const;
    std::vector<int> Folders() const; ///< In the order of the grid
    const std::string& Name(int folder) const;
    int FolderOf(int game) const; ///< GRID if it is in none

    /// Whether the player has made an order. Before that, only the folders matter.
    bool Ordered() const {
        return ordered;
    }

    /// Whether there is anything that the next start has to know.
    bool WorthWriting() const {
        return ordered || !folders.empty();
    }

    /// `place` counts what Grid() shows. Returns the number of the folder.
    int MakeFolder(std::string_view name, int place);
    void Rename(int folder, std::string_view name);

    /// Its games go to the place where it was.
    void RemoveFolder(int folder);

    /// Moves a thing to a place between those that Grid() or GamesIn() show without it. Returns
    /// false if it cannot go there: a folder does not go into a folder.
    bool Move(const Entry& what, int to, int place);

    /// From now on the grid or a folder is in this order. What is missing stays behind the thing
    /// that it stood behind.
    void SetOrder(std::span<const Entry> order);
    void SetOrder(int folder, std::span<const int> games);

private:
    struct Item {
        GameFile file;
        int game = -1;       ///< -1: missing
        bool gone = false;   ///< It was already missing in the last whole list
        bool placed = false; ///< The player has put it where it is
    };
    struct Slot {
        int folder = 0; ///< 0: a game
        Item item;
    };
    struct Folder {
        std::string name;
        std::vector<Item> items;
    };

    static constexpr int NOWHERE = -1;
    static constexpr int LOOSE = -2; ///< At the end of the grid for now

    static bool IsThere(const Item& item) {
        return item.game >= 0;
    }
    static bool IsThere(const Slot& slot) {
        return slot.folder != 0 || IsThere(slot.item);
    }

    template <typename Work>
    void ForItems(Work&& work); ///< Calls work(item, folder)

    /// Files that have another path now. Paths that are in the list twice only count once.
    bool FindMoved(const std::vector<bool>& twice);
    bool FindCopies(); ///< Takes copies of files that are gone
    void TakePaths();
    void AddLoose(); ///< Gives them a place of their own

    std::vector<Slot> grid;
    std::map<int, Folder> folders;
    std::vector<int> loose;
    std::vector<int> where; ///< The folder of each game, or NOWHERE or LOOSE
    std::vector<GameFile> files;
    int last_folder = 0;
    bool ordered = false;
};

struct ArrangementFile {
    Arrangement arrangement;
    /// There is a file that holds more than what is known of it. It should only be written over if
    /// the player changes something, and then be kept.
    bool keep = false;
    bool unread = false; ///< It could not be read, but maybe later
};

/// `path` is UTF-8. A damaged file is kept with ".bad" behind its name, and an empty arrangement
/// takes its place. A file that another program has open right now is tried a few times.
ArrangementFile LoadArrangement(const std::string& path, int tries = 5);

/// Writes a file beside it first, so that there is always a whole one. With `keep`, the one that is
/// there stays with ".old" behind its name, or nothing is written.
bool SaveArrangement(const std::string& path, std::string_view text, bool keep = false);

} // namespace Fusion::Launcher
