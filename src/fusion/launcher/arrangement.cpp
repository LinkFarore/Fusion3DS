// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <chrono>
#include <iterator>
#include <limits>
#include <optional>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <fmt/format.h>
#include <json.hpp>
#include "common/file_util.h"
#include "common/logging/log.h"
#include "fusion/launcher/arrangement.h"

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace Fusion::Launcher {

namespace {

using Json = nlohmann::json;

constexpr std::size_t MAX_NAME = 200;              // In bytes
constexpr std::size_t MAX_FILE = 64 * 1024 * 1024; // More than that is no file of ours
constexpr int NO_KEY = std::numeric_limits<int>::min();

/// Names come from a file that anyone can edit.
std::string CleanName(std::string_view name) {
    std::string clean;
    for (const char c : name.substr(0, MAX_NAME)) {
        clean += static_cast<unsigned char>(c) < 0x20 || c == 0x7F ? ' ' : c;
    }
    if (name.size() > MAX_NAME) {
        // Not in the middle of a letter
        while (!clean.empty() && (static_cast<unsigned char>(clean.back()) & 0xC0) == 0x80) {
            clean.pop_back();
        }
        if (!clean.empty() && static_cast<unsigned char>(clean.back()) >= 0xC0) {
            clean.pop_back();
        }
    }
    const auto first = clean.find_first_not_of(' ');
    return first == std::string::npos
               ? std::string{}
               : clean.substr(first, clean.find_last_not_of(' ') - first + 1);
}

u64 ParseId(const std::string& text) {
    if (text.empty() || text.size() > 16 ||
        text.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) {
        return 0;
    }
    return std::stoull(text, nullptr, 16);
}

/// The place in a list with missing things that stands for a place among those that are there.
template <typename T, typename IsThere>
std::ptrdiff_t RealPlace(const std::vector<T>& list, int place, IsThere&& is_there) {
    std::ptrdiff_t behind = -1; // The last one that is there
    int count = 0;
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (!is_there(list[i])) {
            continue;
        }
        if (place <= 0) {
            return static_cast<std::ptrdiff_t>(i);
        }
        behind = static_cast<std::ptrdiff_t>(i);
        if (++count == place) {
            break;
        }
    }
    return behind < 0 ? std::ssize(list) : behind + 1;
}

/// Puts the things with these keys in this order. Others stay behind the one that they stood
/// behind.
template <typename T, typename KeyOf>
void Sort(std::vector<T>& list, const std::vector<int>& keys, KeyOf&& key_of) {
    std::unordered_map<int, std::size_t> group; // 0 is for those in front of all
    for (const int key : keys) {
        group.try_emplace(key, group.size() + 1);
    }
    std::vector<std::vector<T>> groups(group.size() + 1);
    std::size_t current = 0;
    for (T& thing : list) {
        const int key = key_of(thing);
        if (const auto it = key == NO_KEY ? group.end() : group.find(key); it != group.end()) {
            current = it->second;
        }
        groups[current].push_back(std::move(thing));
    }
    list.clear();
    for (std::vector<T>& things : groups) {
        std::ranges::move(things, std::back_inserter(list));
    }
}

/// What a file is known by when its folder is another one.
using FileKey = std::pair<u64, std::string_view>;

FileKey KeyOf(const Arrangement::GameFile& file, bool with_name) {
    return {file.program_id, with_name ? FileUtil::GetFilename(file.path) : std::string_view{}};
}

/// Virus scanners and backups keep others from files for a moment.
template <typename Work>
bool Patiently(int tries, Work&& work) {
    while (!work()) {
        if (--tries <= 0) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{40});
    }
    return true;
}

} // Anonymous namespace

// The file

Arrangement::ReadResult Arrangement::Read(std::string_view text) {
    *this = {};
    const Json json = Json::parse(text, nullptr, false);
    if (!json.is_object()) {
        return ReadResult::Damaged;
    }
    const auto version = json.find("version");
    const auto list = json.find("grid");
    if (version == json.end() || !version->is_number_integer() || version->get<s64>() < 1) {
        return ReadResult::Damaged;
    }
    const bool newer = version->get<s64>() > VERSION;
    if (list == json.end() || !list->is_array()) {
        return newer ? ReadResult::Newer : ReadResult::Damaged;
    }

    std::unordered_set<std::string> seen;
    const auto read_game = [&seen](const Json& entry) -> std::optional<Item> {
        if (!entry.is_object()) {
            return std::nullopt;
        }
        const auto path = entry.find("path");
        if (path == entry.end() || !path->is_string()) {
            return std::nullopt;
        }
        Item item{.file = {.path = path->get<std::string>(), .program_id = 0}, .game = -1};
        if (item.file.path.empty() || !seen.insert(item.file.path).second) {
            return std::nullopt; // In two places: the first one counts
        }
        if (const auto id = entry.find("id"); id != entry.end() && id->is_string()) {
            item.file.program_id = ParseId(id->get<std::string>());
        }
        const auto is_set = [&entry](const char* key) {
            const auto it = entry.find(key);
            return it != entry.end() && it->is_boolean() && it->get<bool>();
        };
        item.gone = is_set("missing");
        item.placed = is_set("placed");
        return item;
    };
    for (const Json& entry : *list) {
        if (std::optional<Item> item = read_game(entry)) {
            grid.push_back({.folder = 0, .item = std::move(*item)});
            continue;
        }
        if (!entry.is_object()) {
            continue;
        }
        const auto name = entry.find("folder");
        if (name == entry.end() || !name->is_string()) {
            continue;
        }
        Folder folder{.name = CleanName(name->get<std::string>()), .items = {}};
        if (const auto games = entry.find("games"); games != entry.end() && games->is_array()) {
            for (const Json& game : *games) {
                if (std::optional<Item> item = read_game(game)) {
                    folder.items.push_back(std::move(*item));
                }
            }
        }
        folders.emplace(++last_folder, std::move(folder));
        grid.push_back({.folder = last_folder, .item = {}});
    }
    if (const auto own = json.find("own_order"); own != json.end() && own->is_boolean()) {
        ordered = own->get<bool>();
    }
    return newer ? ReadResult::Newer : ReadResult::Good;
}

std::string Arrangement::Write() const {
    const auto write_game = [](const Item& item) {
        Json game = Json::object();
        game["path"] = item.file.path;
        if (item.file.program_id != 0) {
            game["id"] = fmt::format("{:016X}", item.file.program_id);
        }
        if (item.gone) {
            game["missing"] = true;
        }
        if (item.placed) {
            game["placed"] = true;
        }
        return game;
    };
    Json list = Json::array();
    for (const Slot& slot : grid) {
        if (slot.folder == 0) {
            list.push_back(write_game(slot.item));
            continue;
        }
        const Folder& folder = folders.at(slot.folder);
        Json games = Json::array();
        for (const Item& item : folder.items) {
            games.push_back(write_game(item));
        }
        Json entry = Json::object();
        entry["folder"] = folder.name;
        entry["games"] = std::move(games);
        list.push_back(std::move(entry));
    }
    Json json = Json::object();
    json["version"] = VERSION;
    json["own_order"] = ordered;
    json["grid"] = std::move(list);
    return json.dump(1, ' ', false, Json::error_handler_t::replace);
}

ArrangementFile LoadArrangement(const std::string& path, int tries) {
    ArrangementFile loaded;
    if (!FileUtil::Exists(path)) {
        return loaded;
    }
    std::string text;
    bool ours = true;
    const bool read = Patiently(tries, [&] {
        FileUtil::IOFile file(path, "rb");
        if (!file.IsOpen()) {
            return false;
        }
        ours = file.GetSize() <= MAX_FILE;
        text.resize(ours ? static_cast<std::size_t>(file.GetSize()) : 0);
        return file.ReadBytes(text.data(), text.size()) == text.size();
    });
    if (!read) {
        LOG_ERROR(Frontend, "{} cannot be read", path);
        loaded.keep = loaded.unread = true;
        return loaded;
    }
    const auto result = ours ? loaded.arrangement.Read(text) : Arrangement::ReadResult::Damaged;
    loaded.keep = result == Arrangement::ReadResult::Newer;
    if (result == Arrangement::ReadResult::Damaged) {
        LOG_ERROR(Frontend, "{} is damaged and gets the ending .bad", path);
        loaded.keep = !Patiently(tries, [&path] { return FileUtil::Rename(path, path + ".bad"); });
    }
    return loaded;
}

bool SaveArrangement(const std::string& path, std::string_view text, bool keep) {
    constexpr int TRIES = 5;
    const std::string beside = path + ".new", old = path + ".old";
    FileUtil::CreateFullPath(path);
    {
        FileUtil::IOFile file(beside, "wb");
        bool written = file.IsOpen() && file.WriteBytes(text.data(), text.size()) == text.size() &&
                       file.Flush();
        if (written) {
            // On the disk before it gets its name, or a loss of power could leave an empty file
#ifdef _WIN32
            written = _commit(file.GetFd()) == 0;
#else
            written = fsync(file.GetFd()) == 0;
#endif
        }
        if (!written || !file.Close()) {
            LOG_ERROR(Frontend, "{} could not be written", beside);
            file.Close();
            FileUtil::Delete(beside);
            return false;
        }
    }
    const auto rename = [](const std::string& from, const std::string& to) {
        return Patiently(TRIES, [&] { return FileUtil::Rename(from, to); });
    };
    const bool aside = keep && FileUtil::Exists(path);
    if (aside && !rename(path, old)) {
        FileUtil::Delete(beside);
        return false;
    }
    if (rename(beside, path)) {
        return true;
    }
    if (aside) {
        rename(old, path);
    }
    FileUtil::Delete(beside);
    return false;
}

// What is there

template <typename Work>
void Arrangement::ForItems(Work&& work) {
    for (Slot& slot : grid) {
        if (slot.folder == 0) {
            work(slot.item, GRID);
            continue;
        }
        for (Item& item : folders.at(slot.folder).items) {
            work(item, slot.folder);
        }
    }
}

bool Arrangement::FindMoved(const std::vector<bool>& twice) {
    struct Fit {
        Item* item = nullptr;
        int folder = GRID;
        int game = -1;
        int items = 0, games = 0;
    };
    // Files with the same id are told apart by their names if these are the same as before.
    // Otherwise it is one that was there until now, rather than one that has been away for long.
    struct Round {
        bool with_name, only_recent;
    };
    bool found = false;
    for (const Round round :
         {Round{true, false}, Round{true, true}, Round{false, true}, Round{false, false}}) {
        std::map<FileKey, Fit> fits;
        ForItems([&](Item& item, int folder) {
            if (!IsThere(item) && item.file.program_id != 0 && !(round.only_recent && item.gone)) {
                Fit& fit = fits[KeyOf(item.file, round.with_name)];
                fit.item = &item;
                fit.folder = folder;
                ++fit.items;
            }
        });
        for (std::size_t i = 0; i < files.size() && !fits.empty(); ++i) {
            if (where[i] != NOWHERE || twice[i] || files[i].program_id == 0) {
                continue;
            }
            if (const auto it = fits.find(KeyOf(files[i], round.with_name)); it != fits.end()) {
                it->second.game = static_cast<int>(i);
                ++it->second.games;
            }
        }
        for (const auto& [key, fit] : fits) {
            if (fit.items == 1 && fit.games == 1) {
                fit.item->game = fit.game;
                where[static_cast<std::size_t>(fit.game)] = fit.folder;
                found = true;
            }
        }
        TakePaths(); // The keys are parts of them
    }
    return found;
}

bool Arrangement::FindCopies() {
    struct Fit {
        Item* item = nullptr;
        Item* copy = nullptr;
        int folder = GRID;
        int items = 0, copies = 0;
    };
    std::map<FileKey, Fit> fits;
    ForItems([&](Item& item, int folder) {
        if (!IsThere(item) && item.file.program_id != 0) {
            Fit& fit = fits[KeyOf(item.file, true)];
            fit.item = &item;
            fit.folder = folder;
            ++fit.items;
        }
    });
    if (fits.empty()) {
        return false;
    }
    ForItems([&](Item& item, int folder) {
        if (IsThere(item) && !item.placed && folder == GRID) {
            if (const auto it = fits.find(KeyOf(item.file, true)); it != fits.end()) {
                it->second.copy = &item;
                ++it->second.copies;
            }
        }
    });
    std::vector<const Item*> left; // Their places
    for (const auto& [key, fit] : fits) {
        if (fit.items == 1 && fit.copies == 1) {
            fit.item->game = std::exchange(fit.copy->game, -1);
            where[static_cast<std::size_t>(fit.item->game)] = fit.folder;
            left.push_back(fit.copy);
        }
    }
    TakePaths();
    std::erase_if(grid, [&left](const Slot& slot) {
        return slot.folder == 0 && std::ranges::find(left, &slot.item) != left.end();
    });
    return !left.empty();
}

void Arrangement::TakePaths() {
    ForItems([this](Item& item, int) {
        if (IsThere(item)) {
            item.file.path = files[static_cast<std::size_t>(item.game)].path;
        }
    });
}

bool Arrangement::Update(std::vector<GameFile> files_, std::span<const int> order, bool complete) {
    files = std::move(files_);
    where.assign(files.size(), NOWHERE);
    loose.clear();

    std::unordered_map<std::string_view, int> by_path;
    std::vector<bool> twice(files.size());
    for (std::size_t i = 0; i < files.size(); ++i) {
        twice[i] = !by_path.try_emplace(files[i].path, static_cast<int>(i)).second;
    }
    bool changed = false;
    ForItems([&](Item& item, int folder) {
        const auto it = by_path.find(item.file.path);
        item.game = it == by_path.end() ? -1 : it->second;
        if (item.game >= 0) {
            const auto index = static_cast<std::size_t>(item.game);
            where[index] = folder;
            if (item.file.program_id != files[index].program_id) {
                item.file.program_id = files[index].program_id;
                changed = true;
            }
        }
    });

    if (complete) {
        changed |= FindMoved(twice);
        changed |= FindCopies();
        ForItems([](Item& item, int) { item.gone = !IsThere(item); });
    }

    const auto add = [&](int game) {
        const auto index = static_cast<std::size_t>(game);
        if (index < files.size() && where[index] == NOWHERE && !twice[index]) {
            where[index] = LOOSE;
            loose.push_back(game);
        }
    };
    std::ranges::for_each(order, add);
    for (int game = 0; game < static_cast<int>(files.size()); ++game) {
        add(game); // Those that `order` has left out
    }
    if (complete && !loose.empty()) {
        AddLoose();
        changed = true;
    }
    return changed;
}

void Arrangement::AddLoose() {
    for (const int game : loose) {
        const auto index = static_cast<std::size_t>(game);
        grid.push_back({.folder = 0, .item = {.file = files[index], .game = game}});
        where[index] = GRID;
    }
    loose.clear();
}

std::vector<Arrangement::Entry> Arrangement::Grid() const {
    std::vector<Entry> entries;
    entries.reserve(grid.size() + loose.size());
    for (const Slot& slot : grid) {
        if (IsThere(slot)) {
            entries.push_back({.folder = slot.folder, .game = slot.item.game});
        }
    }
    for (const int game : loose) {
        entries.push_back({.folder = 0, .game = game});
    }
    return entries;
}

std::vector<int> Arrangement::GamesIn(int folder) const {
    std::vector<int> games;
    if (const auto it = folders.find(folder); it != folders.end()) {
        for (const Item& item : it->second.items) {
            if (IsThere(item)) {
                games.push_back(item.game);
            }
        }
    }
    return games;
}

int Arrangement::MissingIn(int folder) const {
    const auto it = folders.find(folder);
    return it == folders.end()
               ? 0
               : static_cast<int>(std::ranges::count_if(
                     it->second.items, [](const Item& item) { return !IsThere(item); }));
}

bool Arrangement::HasFolder(int folder) const {
    return folders.contains(folder);
}

std::vector<int> Arrangement::Folders() const {
    std::vector<int> list;
    for (const Slot& slot : grid) {
        if (slot.folder != 0) {
            list.push_back(slot.folder);
        }
    }
    return list;
}

const std::string& Arrangement::Name(int folder) const {
    static const std::string none;
    const auto it = folders.find(folder);
    return it == folders.end() ? none : it->second.name;
}

int Arrangement::FolderOf(int game) const {
    const auto index = static_cast<std::size_t>(game);
    return game >= 0 && index < where.size() ? std::max(GRID, where[index]) : GRID;
}

// Changes

int Arrangement::MakeFolder(std::string_view name, int place) {
    const auto at = RealPlace(grid, place, [](const Slot& slot) { return IsThere(slot); });
    folders.emplace(++last_folder, Folder{.name = CleanName(name), .items = {}});
    grid.insert(grid.begin() + at, {.folder = last_folder, .item = {}});
    return last_folder;
}

void Arrangement::Rename(int folder, std::string_view name) {
    if (const auto it = folders.find(folder); it != folders.end()) {
        it->second.name = CleanName(name);
    }
}

void Arrangement::RemoveFolder(int folder) {
    const auto it = folders.find(folder);
    const auto slot = std::ranges::find(grid, folder, &Slot::folder);
    if (it == folders.end() || folder == GRID || slot == grid.end()) {
        return;
    }
    std::vector<Slot> games;
    for (Item& item : it->second.items) {
        if (IsThere(item)) {
            where[static_cast<std::size_t>(item.game)] = GRID;
        }
        games.push_back({.folder = 0, .item = std::move(item)});
    }
    folders.erase(it);
    grid.insert(grid.erase(slot), std::make_move_iterator(games.begin()),
                std::make_move_iterator(games.end()));
}

bool Arrangement::Move(const Entry& what, int to, int place) {
    const auto is_there = [](const auto& thing) { return IsThere(thing); };
    if (to != GRID && (what.folder != 0 || !HasFolder(to))) {
        return false;
    }
    AddLoose();
    if (what.folder != 0) {
        const auto slot = std::ranges::find(grid, what.folder, &Slot::folder);
        if (slot == grid.end()) {
            return false;
        }
        grid.erase(slot);
        grid.insert(grid.begin() + RealPlace(grid, place, is_there),
                    {.folder = what.folder, .item = {}});
        return true;
    }

    const auto index = static_cast<std::size_t>(what.game);
    if (what.game < 0 || index >= where.size() || where[index] == NOWHERE) {
        return false;
    }
    Item item;
    if (where[index] == GRID) {
        const auto slot = std::ranges::find_if(grid, [&what](const Slot& other) {
            return other.folder == 0 && other.item.game == what.game;
        });
        item = std::move(slot->item);
        grid.erase(slot);
    } else {
        std::vector<Item>& items = folders.at(where[index]).items;
        const auto it = std::ranges::find(items, what.game, &Item::game);
        item = std::move(*it);
        items.erase(it);
    }
    item.placed = true;
    if (to == GRID) {
        grid.insert(grid.begin() + RealPlace(grid, place, is_there),
                    {.folder = 0, .item = std::move(item)});
    } else {
        std::vector<Item>& items = folders.at(to).items;
        items.insert(items.begin() + RealPlace(items, place, is_there), std::move(item));
    }
    where[index] = to;
    return true;
}

void Arrangement::SetOrder(std::span<const Entry> order) {
    AddLoose();
    // Folders and games in one kind of number
    std::vector<int> keys;
    keys.reserve(order.size());
    for (const Entry& entry : order) {
        if (entry.folder > 0 || entry.game >= 0) {
            keys.push_back(entry.folder != 0 ? -entry.folder : entry.game);
        }
    }
    Sort(grid, keys, [](const Slot& slot) {
        return slot.folder != 0 ? -slot.folder : IsThere(slot.item) ? slot.item.game : NO_KEY;
    });
    ordered = true;
}

void Arrangement::SetOrder(int folder, std::span<const int> games) {
    if (const auto it = folders.find(folder); it != folders.end()) {
        Sort(it->second.items, std::vector<int>(games.begin(), games.end()),
             [](const Item& item) { return IsThere(item) ? item.game : NO_KEY; });
    }
}

} // namespace Fusion::Launcher
