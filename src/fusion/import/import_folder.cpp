// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cstdlib>
#include <map>
#include <system_error>
#include <utility>
#include <fmt/format.h>
#include "common/file_util.h"
#include "fusion/import/import_files.h"
#include "fusion/import/import_folder.h"
#include "fusion/mii/mii_file.h"

namespace fs = std::filesystem;

namespace Fusion::Import {

namespace {

/// The only one that the emulator knows, for the console and for the SD card
constexpr std::string_view ZeroId = "00000000000000000000000000000000";
/// The save of the console with its settings. The emulator makes one as soon as it needs a name.
constexpr std::string_view ConsoleSettingsId = "00010017";

/// Extra data of the console with its Miis and Play Coins. A console makes both when it starts.
constexpr std::string_view MiiFolderId = "f000000b";
constexpr std::string_view MiiFileName = "CFL_DB.dat";

/// Larger saves are not compared, and count as different. Most are smaller than 1 MB.
constexpr u64 MostToCompare = 64 << 20;

/// The newest play_time.bin. Older versions had it in another folder.
fs::path TheirPlayTimes(const Folders& theirs) {
    const fs::path name = FromText(PlayTimeFile);
    const fs::path now = theirs.user / "sysdata" / name;
    return IsThere(now) ? now : theirs.user / "log" / name;
}

bool IsUserFolder(const fs::path& folder) {
    if (!IsFolder(folder)) {
        return false;
    }
    std::error_code error;
    return fs::is_regular_file(folder / "config" / FromText(ConfigFile), error) ||
           std::ranges::any_of(std::array{"sdmc", "nand", "sysdata", "load", "cheats"},
                               [&folder](const char* name) { return IsFolder(folder / name); });
}

Source MakeSource(std::string name, const fs::path& user, const fs::path& config) {
    Source source{std::move(name), {Root(user), Root(config), {}, {}}, {}};
    source.folders.sdmc = source.folders.user / "sdmc";
    source.folders.nand = source.folders.user / "nand";
    const auto storage = CustomStorage(ReadIni(source.folders.config / FromText(ConfigFile)));
    if (!storage) {
        return source;
    }
    const auto use = [&source](const std::string& text, fs::path& folder) {
        const fs::path path = FromText(text);
        if (path.empty() || path.is_relative()) {
            return;
        }
        // Also if it is not there. What lies in the usual folder is older than that.
        folder = Root(path);
        if (!IsFolder(folder) && source.missing.empty()) {
            source.missing = ToText(folder);
        }
    };
    use(storage->sdmc, source.folders.sdmc);
    const bool card_is_there = source.missing.empty();
    use(storage->nand, source.folders.nand);
    source.only_console_missing = card_is_there && !source.missing.empty();
    return source;
}

/// Looks at what is there, and at what we have.
class Planner {
public:
    Planner(Plan& plan_, const KeepGoing& keep_going_, const Wanted& wanted_)
        : plan{plan_}, theirs{plan_.source.folders}, ours{plan_.ours}, keep_going{keep_going_},
          wanted{wanted_} {}

    void Run() {
        SdCard();
        Nand();
        SystemFiles();
        Packs();
        Cheats();
        Settings();
        States();
    }

private:
    bool Goes() {
        stopped = stopped || (keep_going && !keep_going());
        return !stopped;
    }

    void Tell(const fs::path& path, Reason reason, int code) {
        plan.problems.push_back({ToText(path), reason, code});
    }

    /// The names in a folder, in order. No folder is like an empty one.
    std::vector<fs::path> Names(const fs::path& folder) {
        std::vector<fs::path> names;
        if (!Goes() || !IsThere(folder)) {
            return names;
        }
        std::error_code error;
        for (fs::directory_iterator it(folder, error), end; !error && it != end;
             it.increment(error)) {
            const fs::path name = it->path().filename();
            if (!IsJunk(name)) {
                names.push_back(name);
            }
        }
        if (error) {
            Tell(folder, ReasonOf(error, false), error.value());
        }
        std::ranges::sort(names);
        return names;
    }

    /// Where a name is in a folder of ours. Azahar writes the same number in small or in capital
    /// letters, which are two folders on some systems but one save.
    fs::path OurPath(const fs::path& folder, const fs::path& name) {
        auto it = our_names.find(folder);
        if (it == our_names.end()) {
            it = our_names.emplace(folder, std::map<std::string, fs::path>{}).first;
            std::error_code error;
            for (fs::directory_iterator entry(folder, error), end; !error && entry != end;
                 entry.increment(error)) {
                const fs::path there = entry->path().filename();
                it->second.emplace(Lower(ToText(there)), there);
            }
        }
        if (IsThere(folder / name)) {
            return folder / name;
        }
        const auto found = it->second.find(Lower(ToText(name)));
        return folder / (found == it->second.end() ? name : found->second);
    }

    bool IsShared(const fs::path& folder) {
        const auto [it, is_new] = shared.try_emplace(folder, false);
        if (is_new) {
            it->second = IsInside(folder, theirs);
        }
        return it->second;
    }

    struct Contents {
        u64 bytes = 0;
        std::size_t files = 0;
        fs::file_time_type time = fs::file_time_type::min();
    };
    Contents Measure(const fs::path& path) {
        Contents contents;
        std::error_code error;
        if (fs::is_regular_file(path, error)) {
            contents.files = 1;
            contents.bytes = fs::file_size(path, error);
            if (error) {
                contents.bytes = 0;
            }
            contents.time = fs::last_write_time(path, error);
            return contents;
        }
        const Visitor visitor{
            .file =
                [&](const FoundFile& file) {
                    contents.bytes += file.bytes;
                    ++contents.files;
                    contents.time = std::max(contents.time, file.time);
                    return contents.files % 256 != 0 || Goes();
                },
            // Told when it is copied. It counts, so that the player hears of it at all.
            .problem = [&contents](const fs::path&, Reason, int) { ++contents.files; },
        };
        Walk(path, visitor);
        return contents;
    }

    /// Something that comes over in one step. `folder` is ours.
    void Add(Kind kind, u64 title_id, const fs::path& from, const fs::path& folder,
             std::string name, bool whole) {
        if (!Goes() || (wanted && !wanted(kind, title_id, name))) {
            return;
        }
        const Contents contents = Measure(from);
        if (contents.files == 0) {
            return; // Empty folders are made when they are needed
        }
        Item item{.kind = kind};
        item.title_id = title_id;
        item.name = std::move(name);
        item.from = from;
        item.to = OurPath(folder, from.filename());
        item.whole = whole;
        item.bytes = contents.bytes;
        item.files = contents.files;
        item.time = contents.time;
        if (IsShared(folder) || IsShared(item.to)) {
            item.state = State::Shared;
        } else if (HasFiles(item.to)) {
            item.state = State::Kept;
            if (SectionOf(kind) == Section::Saves) {
                item.our_time = Measure(item.to).time;
                if (AreAlike(from, item.to, MostToCompare)) {
                    item.state = State::Same;
                }
            }
        }
        plan.items.push_back(std::move(item));
    }

    /// Things that belong to no save: each comes over if we have none of that name. In folders that
    /// both have, this goes `levels` deeper.
    void AddTree(Kind kind, const fs::path& from, const fs::path& to, const std::string& name,
                 int levels, const std::function<bool(const std::string&)>& skip = {}) {
        for (const fs::path& entry : Names(from)) {
            const std::string text = ToText(entry);
            if (skip && skip(Lower(text))) {
                continue;
            }
            const fs::path ours_there = OurPath(to, entry);
            if (levels > 0 && IsFolder(from / entry) && IsFolder(ours_there) &&
                HasFiles(ours_there)) {
                AddTree(kind, from / entry, ours_there, name + '/' + text, levels - 1);
            } else {
                Add(kind, 0, from / entry, to, name + '/' + text, false);
            }
        }
    }

    /// An old save that was put aside when theirs is a folder of ours, or a copy of one
    static bool IsAside(const fs::path& name) {
        return ToText(name).find(AsideMark) != std::string::npos;
    }

    /// Installed titles and their saves
    void Titles(const fs::path& from, const fs::path& to, const std::string& name, bool system) {
        for (const fs::path& high : Names(from)) {
            const auto high_id = ParseHex(ToText(high), 8);
            for (const fs::path& low : Names(from / high)) {
                const auto low_id = ParseHex(ToText(low), 8);
                const u64 title_id = high_id && low_id ? (*high_id << 32) | *low_id : 0;
                const fs::path folder = OurPath(OurPath(to, high), low);
                for (const fs::path& part : Names(from / high / low)) {
                    const std::string text = Lower(ToText(part));
                    if (IsAside(part)) {
                        continue;
                    }
                    const bool save = text == "data";
                    const Kind kind = save     ? (system ? Kind::SystemSave : Kind::Save)
                                      : system ? Kind::SystemFile
                                               : Kind::Title;
                    Add(kind, title_id, from / high / low / part, folder,
                        fmt::format("{}/{}/{}/{}", name, ToText(high), ToText(low), text), true);
                }
            }
        }
    }

    /// Folders with two numbers, each of which holds one save
    void SavesIn(Kind kind, const fs::path& from, const fs::path& to, const std::string& name) {
        for (const fs::path& first : Names(from)) {
            const std::string text = name + '/' + ToText(first);
            if (IsAside(first)) {
                continue;
            }
            if (kind == Kind::SystemSave) {
                // What it holds is described by files beside the second one, so they are one
                const bool settings = Lower(ToText(first)) == ConsoleSettingsId;
                Add(settings ? Kind::ConsoleSettings : kind, 0, from / first, to, text, true);
                continue;
            }
            for (const fs::path& second : Names(from / first)) {
                if (IsAside(second)) {
                    continue;
                }
                Add(kind, GameOfExtraData(ToText(second)), from / first / second,
                    OurPath(to, first), text + '/' + ToText(second), true);
            }
        }
    }

    /// Games use the number of their title for this, too
    static u64 GameOfExtraData(const std::string& name) {
        const auto number = ParseHex(name, 8);
        return number && *number != 0 && *number < 0x1000000 ? 0x0004000000000000 | (*number << 8)
                                                             : 0;
    }

    /// The save of a game and its extra data come from the same player. If we have one of the two,
    /// the other one does not come by itself.
    void KeepPartsTogether(const fs::path& our_titles) {
        for (Item& extra : plan.items) {
            if (extra.kind != Kind::ExtraData || extra.title_id == 0) {
                continue;
            }
            const auto save = std::ranges::find_if(plan.items, [&extra](const Item& item) {
                return item.kind == Kind::Save && item.title_id == extra.title_id;
            });
            if (save == plan.items.end()) {
                const auto half = [&extra](int shift) {
                    return fmt::format("{:08x}", static_cast<u32>(extra.title_id >> shift));
                };
                const fs::path game = OurPath(OurPath(our_titles, half(32)), half(0));
                extra.is_part = HasFiles(OurPath(game, "data"));
            } else if (save->state == State::New) {
                save->is_part = save->is_part || extra.state == State::Kept;
            } else {
                // With the very same save, this is what is missing of it
                extra.is_part = save->state == State::Kept;
            }
        }
    }

    void SdCard() {
        const fs::path nintendo = FromText("Nintendo 3DS");
        const fs::path id = FromText(ZeroId);
        const fs::path from = theirs.sdmc / nintendo / id / id;
        const fs::path to = ours.sdmc / nintendo / id / id;
        Titles(from / "title", to / "title", "title", false);
        SavesIn(Kind::ExtraData, from / "extdata", to / "extdata", "extdata");
        KeepPartsTogether(to / "title");
        plan.ours_has_saves = !IsUnused(to / "title") || !IsUnused(to / "extdata");
        AddTree(Kind::SdFile, from, to, "Nintendo 3DS", 2,
                [](const std::string& name) { return name == "title" || name == "extdata"; });
        // Folders of a real console are here as well if somebody has copied its card. Nothing can
        // read them.
        AddTree(
            Kind::SdFile, theirs.sdmc / nintendo, ours.sdmc / nintendo, "Nintendo 3DS", 2,
            [](const std::string& name) { return ParseHex(name.substr(0, 16), 16).has_value(); });
        AddTree(Kind::SdFile, theirs.sdmc, ours.sdmc, "sdmc", 2,
                [](const std::string& name) { return name == "nintendo 3ds"; });
    }

    /// We nearly always have files there, but often no Miis. So each file is looked at by itself.
    void MiiFolder(const fs::path& from, const fs::path& to, const std::string& name) {
        const fs::path miis = FromText("user") / FromText(MiiFileName);
        const auto read = [](const fs::path& path) {
            const std::string text = ReadText(path).value_or(std::string{});
            return std::vector<u8>(text.begin(), text.end());
        };
        const auto theirs_read = read(from / miis);
        const bool has_miis = MiiFile::IsWhole(theirs_read) && MiiFile::HasMiis(theirs_read);
        if (!HasFiles(to)) {
            plan.brings_miis = has_miis; // With the whole folder
            return;
        }
        if (IsThere(from / miis) && !MiiFile::IsWhole(theirs_read)) {
            Tell(from / miis, Reason::CannotRead, 0);
        }
        const fs::path our_user = OurPath(to, "user");
        for (const fs::path& file : Names(from / "user")) {
            if (file != miis.filename() && !IsAside(file) && !IsThere(OurPath(our_user, file))) {
                Add(Kind::SystemSave, 0, from / "user" / file, our_user,
                    name + "/user/" + ToText(file), true);
            }
        }
        if (!has_miis || !Goes()) {
            return;
        }
        Item item{.kind = Kind::Miis};
        item.name = name + "/user/" + std::string{MiiFileName};
        item.from = from / miis;
        item.to = OurPath(our_user, miis.filename());
        item.whole = true;
        item.bytes = theirs_read.size();
        item.files = 1;
        std::error_code error;
        item.time = fs::last_write_time(item.from, error);
        if (IsShared(item.to)) {
            item.state = State::Shared;
        } else if (const auto ours_read = read(item.to); MiiFile::IsWhole(ours_read)) {
            const auto merged = MiiFile::Merge(ours_read, theirs_read);
            plan.miis_without_room = merged.left_out;
            item.state = merged.added != 0      ? State::New
                         : merged.left_out != 0 ? State::Kept
                                                : State::Same;
        }
        plan.brings_miis = item.state == State::New;
        plan.items.push_back(std::move(item));
    }

    void Nand() {
        const fs::path id = FromText(ZeroId);
        const fs::path data = FromText("data");
        Titles(theirs.nand / id / "title", ours.nand / id / "title", "nand/title", true);
        AddTree(Kind::SystemFile, theirs.nand / id, ours.nand / id, "nand", 2,
                [](const std::string& name) { return name == "title"; });
        const fs::path from = theirs.nand / data / id;
        const fs::path to = ours.nand / data / id;
        SavesIn(Kind::SystemSave, from / "sysdata", to / "sysdata", "nand/sysdata");
        // Of the console as well, but by two numbers
        for (const fs::path& first : Names(from / "extdata")) {
            for (const fs::path& second : Names(from / "extdata" / first)) {
                if (Lower(ToText(second)) == MiiFolderId) {
                    MiiFolder(from / "extdata" / first / second,
                              OurPath(OurPath(to / "extdata", first), second),
                              "nand/extdata/" + ToText(first) + '/' + ToText(second));
                }
                Add(Kind::SystemSave, 0, from / "extdata" / first / second,
                    OurPath(to / "extdata", first),
                    "nand/extdata/" + ToText(first) + '/' + ToText(second), true);
            }
        }
        AddTree(Kind::SystemFile, from, to, "nand/data", 1,
                [](const std::string& name) { return name == "sysdata" || name == "extdata"; });
        AddTree(Kind::SystemFile, theirs.nand, ours.nand, "nand", 2, [](const std::string& name) {
            return name == "data" || name == "tmp" || name == ZeroId;
        });
    }

    void SystemFiles() {
        AddTree(Kind::SystemFile, theirs.user / "sysdata", ours.user / "sysdata", "sysdata", 1,
                [](const std::string& name) { return name == PlayTimeFile; });
        KeepIdentity();

        const fs::path times = TheirPlayTimes(theirs);
        if (const auto text = ReadText(times); text && Goes()) {
            Item item{.kind = Kind::PlayTime};
            item.name = PlayTimeFile;
            item.from = times;
            item.to = ours.user / "sysdata" / FromText(PlayTimeFile);
            item.whole = true;
            item.bytes = text->size();
            item.files = 1;
            const PlayTimes theirs_read = ParsePlayTimes(*text);
            PlayTimes all = ParsePlayTimes(ReadText(item.to).value_or(std::string{}));
            if (theirs_read.empty()) {
                return;
            }
            if (IsShared(item.to)) {
                item.state = State::Shared;
            } else if (!AddPlayTimes(all, theirs_read)) {
                item.state = State::Kept;
            }
            plan.items.push_back(std::move(item));
        }
    }

    /// These files say which console it is, and only fit together. If we have some of another
    /// console, all of ours stay.
    void KeepIdentity() {
        const auto files = [](const Folders& folders) {
            return std::array{
                folders.nand / "rw" / "sys" / "SecureInfo_A",
                folders.nand / "rw" / "sys" / "LocalFriendCodeSeed_B",
                folders.nand / "private" / "movable.sed",
                folders.user / "sysdata" / "otp.bin",
            };
        };
        const auto identity = files(ours);
        const auto other = files(theirs);
        bool is_same = true;
        for (std::size_t i = 0; i < identity.size(); ++i) {
            is_same =
                is_same && (!IsThere(identity[i]) || ReadText(identity[i]) == ReadText(other[i]));
        }
        if (is_same) {
            return;
        }
        for (Item& item : plan.items) {
            const bool holds_one = std::ranges::any_of(identity, [&item](const fs::path& path) {
                // The file itself, or a folder with it
                const auto [end, unused] = std::ranges::mismatch(item.to, path);
                return end == item.to.end();
            });
            if (item.kind == Kind::SystemFile && item.state == State::New && holds_one) {
                item.state = State::Kept;
            }
        }
    }

    void Packs() {
        const fs::path from = theirs.user / "load";
        const fs::path to = ours.user / "load";
        for (const auto& [folder, kind] :
             {std::pair{"textures", Kind::Textures}, std::pair{"mods", Kind::Mod}}) {
            for (const fs::path& name : Names(from / folder)) {
                Add(kind, ParseHex(ToText(name), 16).value_or(0), from / folder / name, to / folder,
                    fmt::format("load/{}/{}", folder, ToText(name)), false);
            }
        }
        AddTree(Kind::Mod, from, to, "load", 1,
                [](const std::string& name) { return name == "textures" || name == "mods"; });
        // The rest of this folder is a cache of the graphics card
        for (const fs::path& folder : {fs::path{}, fs::path{"anaglyph"}}) {
            const auto no_filter = [](const std::string& name) { return !name.ends_with(".glsl"); };
            AddTree(Kind::Filter, theirs.user / "shaders" / folder, ours.user / "shaders" / folder,
                    "shaders", 0, no_filter);
        }
    }

    void Cheats() {
        for (const fs::path& name : Names(theirs.user / "cheats")) {
            Add(Kind::Cheats, ParseHex(ToText(name.stem()), 16).value_or(0),
                theirs.user / "cheats" / name, ours.user / "cheats", "cheats/" + ToText(name),
                false);
        }
    }

    void Settings() {
        const Forbidden never = ForbiddenFolders(plan.source);
        const Ini settings = ReadIni(theirs.config / FromText(ConfigFile));
        plan.settings =
            LookAtSettings(ReadIni(ours.config / FromText(ConfigFile)), settings, never);
        const fs::path from = theirs.config / "custom";
        const fs::path to = ours.config / "custom";
        for (const fs::path& name : Names(from)) {
            const auto title_id = ParseHex(ToText(name.stem()), 16);
            if (!title_id || Lower(ToText(name.extension())) != ".ini") {
                continue;
            }
            const auto text = ReadText(from / name);
            if (text && FilterGameSettings(*text, never).empty()) {
                continue;
            }
            Add(Kind::GameSettings, *title_id, from / name, to, "config/custom/" + ToText(name),
                false);
        }
    }

    void States() {
        const Visitor visitor{.file = [this](const FoundFile& file) {
            plan.states += Lower(ToText(file.relative.extension())) == ".cst" ? 1 : 0;
            return true;
        }};
        if (Goes() && IsFolder(theirs.user / "states")) {
            Walk(theirs.user / "states", visitor);
        }
    }

    Plan& plan;
    const Folders& theirs;
    const Folders& ours;
    const KeepGoing& keep_going;
    const Wanted& wanted;
    bool stopped = false;
    std::map<fs::path, std::map<std::string, fs::path>> our_names;
    std::map<fs::path, bool> shared;
};

} // Anonymous namespace

Places SystemPlaces() {
    Places places;
#ifdef _WIN32
    places.roaming = FromText(FileUtil::AppDataRoamingDirectory());
#else
    places.home = FromText(FileUtil::GetHomeDirectory());
    const auto variable = [](const char* name) {
        const char* const value = std::getenv(name);
        const fs::path path = value ? FromText(value) : fs::path{};
        return path.is_absolute() ? path : fs::path{};
    };
    places.data = variable("XDG_DATA_HOME");
    places.config = variable("XDG_CONFIG_HOME");
#endif
    return places;
}

std::vector<Source> FindSources(const Places& places) {
    struct Program {
        const char* name;    ///< Of its folder on Windows and macOS
        const char* xdg;     ///< The same elsewhere
        const char* flatpak; ///< Its id there
    };
    constexpr std::array programs{
        Program{"Azahar", "azahar-emu", "org.azahar_emu.Azahar"},
        Program{"Lime3DS", "lime3ds-emu", "io.github.lime3ds.Lime3DS"},
        Program{"Citra", "citra-emu", "org.citra_emu.citra"},
    };
    std::vector<Source> sources;
    const auto look = [&sources](const char* name, const fs::path& user, const fs::path& config) {
        const bool known = std::ranges::any_of(sources, [&](const Source& other) {
            return IsSameFolder(other.folders.user, user) ||
                   IsSameFolder(other.folders.config, config);
        });
        std::error_code error;
        const bool has_settings = fs::is_regular_file(config / FromText(ConfigFile), error);
        if (known || (!has_settings && !IsUserFolder(user))) {
            return;
        }
        const bool used =
            has_settings ||
            std::ranges::any_of(std::array{"sdmc", "nand", "sysdata", "load", "cheats"},
                                [&user](const char* part) { return !IsUnused(user / part); });
        if (used) {
            sources.push_back(MakeSource(name, user, config));
        }
    };
    for (const Program& program : programs) {
        if (!places.roaming.empty()) {
            const fs::path user = places.roaming / program.name;
            look(program.name, user, user / "config");
        }
        if (!places.data.empty() || !places.config.empty()) {
            const fs::path data = places.data.empty() ? places.home / ".local/share" : places.data;
            const fs::path config = places.config.empty() ? places.home / ".config" : places.config;
            look(program.name, data / program.xdg, config / program.xdg);
        }
        if (places.home.empty()) {
            continue;
        }
        look(program.name, places.home / ".local/share" / program.xdg,
             places.home / ".config" / program.xdg);
        const fs::path mac = places.home / "Library/Application Support" / program.name;
        look(program.name, mac, mac / "config");
        const fs::path flatpak = places.home / ".var/app" / program.flatpak;
        look(program.name, flatpak / "data" / program.xdg, flatpak / "config" / program.xdg);
    }
    return sources;
}

std::optional<Source> OpenSource(const fs::path& folder, const Places& places) {
    const fs::path chosen = Root(folder);
    const auto open = [&places](const fs::path& user) -> std::optional<Source> {
        if (!IsUserFolder(user)) {
            return std::nullopt;
        }
        // On Linux the settings are in another place
        for (Source& source : FindSources(places)) {
            if (IsSameFolder(source.folders.user, user)) {
                return std::move(source);
            }
        }
        const std::string path = Lower(ToText(user));
        const char* const name = path.find("citra") != std::string::npos     ? "Citra"
                                 : path.find("lime3ds") != std::string::npos ? "Lime3DS"
                                                                             : "Azahar";
        return MakeSource(name, user, user / "config");
    };
    if (auto source = open(chosen / "user")) {
        return source;
    }
    if (auto source = open(chosen)) {
        return source;
    }
    // One of the folders in it
    if (std::ranges::any_of(std::array{"sdmc", "nand", "sysdata", "load", "cheats", "config"},
                            [&chosen](const char* name) { return chosen.filename() == name; })) {
        if (auto source = open(chosen.parent_path())) {
            return source;
        }
    }
    // Somebody's home folder, or a copy of it
    auto sources = FindSources(Places{.home = chosen, .roaming = chosen, .data = {}, .config = {}});
    if (!sources.empty()) {
        return std::move(sources.front());
    }
    return std::nullopt;
}

bool IsUnused(const fs::path& folder) {
    return !IsThere(folder) || (IsFolder(folder) && !HasFiles(folder));
}

bool IsNewUser(const Folders& ours) {
    const fs::path user = Root(ours.user);
    if (!IsThere(user)) {
        return true;
    }
    // It can be in another place. The log is not enough, because "--version" writes one, too.
    if (IsThere(Root(ours.config) / FromText(ConfigFile))) {
        return false;
    }
    std::error_code error;
    for (fs::directory_iterator it(user, error), end; !error && it != end; it.increment(error)) {
        if (it->path().filename() != "log" && HasFiles(it->path())) {
            return false;
        }
    }
    return !error;
}

Section SectionOf(Kind kind) {
    switch (kind) {
    case Kind::Save:
    case Kind::ExtraData:
    case Kind::ConsoleSettings:
    case Kind::SystemSave:
    case Kind::Miis:
    case Kind::PlayTime:
        return Section::Saves;
    case Kind::Cheats:
        return Section::Cheats;
    case Kind::GameSettings:
        return Section::GameSettings;
    case Kind::SystemFile:
    case Kind::SdFile:
        return Section::Console;
    case Kind::Textures:
    case Kind::Mod:
    case Kind::Filter:
        return Section::Packs;
    case Kind::Title:
        break;
    }
    return Section::Titles;
}

std::size_t Plan::Count(Kind kind, State state) const {
    return static_cast<std::size_t>(std::ranges::count_if(
        items, [&](const Item& item) { return item.kind == kind && item.state == state; }));
}

Plan MakePlan(const Source& source, const Folders& ours, const KeepGoing& keep_going,
              const Wanted& wanted) {
    Plan plan;
    plan.source = source;
    plan.source.folders = Rooted(source.folders);
    plan.ours = Rooted(ours);
    Planner(plan, keep_going, wanted).Run();
    if (wanted) {
        // Miis and play time are put on the list in another way
        std::erase_if(plan.items, [&wanted](const Item& item) {
            return !wanted(item.kind, item.title_id, item.name);
        });
    }
    return plan;
}

Forbidden ForbiddenFolders(const Source& source) {
    Forbidden never;
    std::vector<std::string>& folders = never.folders;
    const auto add = [&folders](const fs::path& path) {
        std::string text = ToText(path);
        if (!text.empty() && std::ranges::find(folders, text) == folders.end()) {
            folders.push_back(std::move(text));
        }
    };
    for (const fs::path& folder :
         {source.folders.user, source.folders.config, source.folders.sdmc, source.folders.nand}) {
        add(folder);
        std::error_code error;
        if (const fs::path real = fs::canonical(folder, error); !error) {
            add(real);
        }
    }
    never.is_inside = [folders = Rooted(source.folders)](const std::string& text) {
        const fs::path path = FromText(text);
        return path.is_absolute() && IsInside(Root(path), folders, false);
    };
    return never;
}

} // namespace Fusion::Import
