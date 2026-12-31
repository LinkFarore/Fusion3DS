// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <system_error>
#include <utility>
#include <fmt/format.h>
#include "common/logging/log.h"
#include "fusion/import/import_files.h"
#include "fusion/standalone/export.h"
#include "fusion/standalone/program_icon.h"
#include "fusion/standalone/standalone.h"

namespace fs = std::filesystem;

namespace Fusion::Standalone {

namespace {

using Import::FromText;
using Import::IsThere;
using Import::Item;
using Import::Kind;
using Import::Lower;
using Import::State;
using Import::ToText;

constexpr std::string_view USER_FOLDER = "user";
constexpr std::string_view NOTE_FILE = "README.txt";

/// Longer names make the paths of saves too long for Windows, see IsTooLong()
constexpr std::size_t MOST_LETTERS = 50;

std::string NoteText(const std::string& name) {
    return fmt::format(
        "{}\r\n\r\n"
        "This folder holds your own copy of the game, and starts it without the rest of "
        "Fusion3DS.\r\n\r\n"
        "- Start the program with the name of the game. Esc opens the menu. On a\r\n"
        "  controller, hold Start and Select together.\r\n"
        "- Your save and settings are in the folder \"user\". They are separate from those in "
        "Fusion3DS.\r\n"
        "- You can move the whole folder, or copy it to another computer of yours.\r\n"
        "- Keep it to yourself. The whole game is in it, so please do not share it or put it "
        "online.\r\n\r\n"
        "Fusion3DS is free software: https://github.com/LinkFarore/Fusion3DS\r\n",
        name);
}

fs::path ProgramName(const std::string& name, const fs::path& program) {
    fs::path file = FromText(FileName(name));
    file += program.extension();
    return file;
}

/// Where a folder of ours is in the new one
Import::Folders NewFolders(const fs::path& folder) {
    const fs::path user = folder / USER_FOLDER;
    return {user, user / "config", user / "sdmc", user / "nand"};
}

/// Where a file is in a folder, or an empty path if it is elsewhere or not there at all
fs::path RelativeTo(const fs::path& folder, const fs::path& file) {
    std::error_code error;
    const fs::path from = fs::canonical(Import::Root(folder), error);
    if (error) {
        return {};
    }
    const fs::path path = fs::canonical(Import::Root(file), error);
    if (error) {
        return {};
    }
    const fs::path relative = path.lexically_relative(from);
    return relative.empty() || *relative.begin() == ".." ? fs::path{} : relative;
}

/// Whether somebody uses the program, so that it cannot be replaced
bool IsInUse(const fs::path& program) {
    if (!IsThere(program)) {
        return false;
    }
    return !std::fstream(program, std::ios::in | std::ios::out | std::ios::binary);
}

/// The size counts, and the time as far as each drive can keep it.
bool IsSameVersion(const fs::path& ours, const fs::path& theirs) {
    return std::ranges::equal(Import::ListFiles(ours), Import::ListFiles(theirs),
                              [](const Import::FoundFile& a, const Import::FoundFile& b) {
                                  const auto apart =
                                      a.time < b.time ? b.time - a.time : a.time - b.time;
                                  return a.relative == b.relative && a.bytes == b.bytes &&
                                         apart < std::chrono::seconds{3};
                              });
}

class Exporter {
public:
    Exporter(const Request& request_, const Options& options_)
        : request{request_}, options{options_}, folder{Import::Root(request_.folder)},
          game{Import::Root(request_.game)}, there{NewFolders(folder)},
          before{Read(folder).value_or(Game{})} {}

    Result Run() {
        result.hindrance = FindHindrance(request);
        if (result.hindrance != Hindrance::None) {
            return std::move(result);
        }
        const bool is_new = before.title_id == 0;
        const bool made_folder = !IsThere(folder);

        MakePlan();
        if (!Goes()) {
            result.stopped = true;
            return std::move(result);
        }
        result.shortage = Import::FindShortage(plan, ALL, options.space_of);
        if (result.shortage) {
            return std::move(result);
        }

        std::error_code error;
        if (!Import::MakeFolders(folder, error)) {
            result.problems.push_back({ToText(folder), Import::Reason::CannotWrite, error.value()});
            return std::move(result);
        }
        // The description comes first and the program last. So a folder that is not complete does
        // not start, and is known at the next try.
        result.done = Describe() && RemoveOld() && WriteSettings() && Copy();
        result.program = program;
        if (result.done) {
            CleanGameSettings();
            SetIcon();
        } else if (is_new) {
            RemoveNew(made_folder);
        } else {
            result.is_incomplete = !IsThere(program);
        }
        return std::move(result);
    }

private:
    static constexpr Import::Choice ALL{true, true, true, true, true, true};

    bool Goes() const {
        return !options.progress || options.progress(0, 0);
    }

    bool IsOfGame(u64 title_id) const {
        const u32 high = static_cast<u32>(title_id >> 32);
        return static_cast<u32>(title_id) == static_cast<u32>(request.title_id) &&
               (high == static_cast<u32>(request.title_id >> 32) || high == 0x0004000E ||
                high == 0x0004008C);
    }

    bool IsOurExtraData(const std::string& name) const {
        const auto number = Import::ParseHex(name.substr(name.rfind('/') + 1), 8);
        return number &&
               (*number == ((request.title_id >> 8) & 0xFFFFFF) ||
                std::ranges::find(request.extra_data, *number) != request.extra_data.end());
    }

    bool IsWanted(Kind kind, u64 title_id, const std::string& name) const {
        switch (kind) {
        case Kind::Title:
            // An installed game that is not the file that we take would only be in it twice
            return IsOfGame(title_id) && (title_id != request.title_id || !installed.empty());
        case Kind::Save:
        case Kind::Textures:
        case Kind::Mod:
        case Kind::Cheats:
        case Kind::GameSettings:
            return IsOfGame(title_id);
        case Kind::ExtraData:
            return IsOurExtraData(name);
        case Kind::ConsoleSettings:
            return true;
        case Kind::SystemSave:
            return Lower(name).ends_with("/f000000b"); // The Miis and Play Coins
        default:
            return false;
        }
    }

    void Add(std::string name, const fs::path& from, const fs::path& to) {
        std::error_code error;
        Item item{.kind = Kind::Title};
        item.name = std::move(name);
        item.from = from;
        item.to = to;
        item.whole = true;
        for (const Import::FoundFile& file : Import::ListFiles(from)) {
            item.bytes += file.bytes;
            ++item.files;
        }
        plan.items.push_back(std::move(item));
    }

    void MakePlan() {
        installed = RelativeTo(request.ours.sdmc, game);
        const Import::Source source{.name = "Fusion3DS", .folders = request.ours, .missing = {}};
        plan = Import::MakePlan(
            source, there, [this] { return Goes(); },
            [this](Kind kind, u64 title_id, const std::string& name) {
                return IsWanted(kind, title_id, name);
            });
        // Of the game itself, updates and DLC, the newest are wanted
        for (Item& item : plan.items) {
            if (item.kind == Kind::Title && item.state == State::Kept &&
                !IsSameVersion(item.from, item.to)) {
                item.state = State::New;
                old.push_back(item.to);
            }
        }

        if (installed.empty()) {
            const fs::path to = folder / ("game" + Lower(ToText(game.extension())));
            const fs::path last = FileOf(folder, before);
            file = to;
            if (!IsThere(to) || !IsSameVersion(game, to)) {
                if (!before.file.empty() && !RelativeTo(folder, last).empty()) {
                    old.push_back(last);
                }
                old.push_back(to);
                Add("game", game, to);
            }
        } else {
            file = there.sdmc / installed;
        }

        const auto refresh = [this](std::string name, const fs::path& from, const fs::path& to) {
            if (IsThere(from)) {
                old.push_back(to);
                Add(std::move(name), from, to);
            }
        };
        const fs::path library = Import::Root(request.library);
        const fs::path code = there.user / "recompiled";
        refresh("code", library, code / library.filename());
        const fs::path made = fs::path{library}.replace_extension(".made");
        refresh("code", made, code / made.filename());

        AddShaders();
        AddProgram(refresh);
    }

    /// What the game needs of the program's own knowledge of its shaders. Without it, it stutters
    /// at first. The rest of that folder only fits to one graphics card.
    void AddShaders() {
        const std::string id = fmt::format("{:016x}", request.title_id);
        for (const char* const api : {"opengl", "vulkan"}) {
            const fs::path place = fs::path{"shaders"} / api / "transferable";
            const fs::path from = Import::Root(request.ours.user) / place;
            std::error_code error;
            for (fs::directory_iterator it(from, error), end; !error && it != end;
                 it.increment(error)) {
                const fs::path name = it->path().filename();
                const fs::path to = there.user / place / name;
                if (Lower(ToText(name)).starts_with(id) && !IsThere(to)) {
                    Add("shaders", it->path(), to);
                }
            }
        }
    }

    template <typename Refresh>
    void AddProgram(const Refresh& refresh) {
        const fs::path ours = Import::Root(request.program);
        const fs::path from = ours.parent_path();
        std::vector<fs::path> names{"qt.conf", "LICENSE.txt", "licences", "plugins"};
        std::error_code error;
        for (fs::directory_iterator it(from, error), end; !error && it != end;
             it.increment(error)) {
            if (Lower(ToText(it->path().extension())) == ".dll") {
                names.push_back(it->path().filename());
            }
        }
        std::ranges::sort(names);
        for (const fs::path& name : names) {
            refresh("program", from / name, folder / name);
        }
        if (before.title_id != 0) {
            old.push_back(folder / ProgramName(before.name, ours));
        }
        program = folder / ProgramName(request.name, ours);
        refresh("program", ours, program);
    }

    bool Failed(const fs::path& path) {
        result.problems.push_back({ToText(path), Import::Reason::CannotWrite});
        return false;
    }

    bool Describe() {
        const Game description{
            .title_id = request.title_id, .name = request.name, .file = PlaceOf(folder, file)};
        if (!Write(folder, description)) {
            return Failed(folder / FILE_NAME);
        }
        const fs::path note = folder / NOTE_FILE;
        return !Import::WriteText(note, NoteText(request.name)) || Failed(note);
    }

    bool RemoveOld() {
        // The program first, because without it nobody starts the rest
        std::ranges::reverse(old);
        for (const fs::path& path : old) {
            std::error_code error;
            fs::remove_all(path, error);
            if (IsThere(path)) {
                return Failed(path);
            }
        }
        return true;
    }

    /// The player's settings, without what only makes sense on this computer
    bool WriteSettings() {
        const fs::path name = FromText(Import::ConfigFile);
        const fs::path to = there.config / name;
        if (IsThere(to)) {
            return true;
        }
        Import::Ini settings;
        Import::MergeSettings(settings, Import::ReadIni(Import::Root(request.ours.config) / name),
                              Import::ControlSettings | Import::PictureSettings |
                                  Import::OtherSettings,
                              Import::ForbiddenFolders(plan.source));
        const auto remove = [&settings](std::string_view section, const std::string& key) {
            settings.Remove(section, key);
            settings.Remove(section, key + "\\default");
        };
        remove("Renderer", "physical_device");
        remove("Audio", "output_device");
        remove("Audio", "input_device");
        remove("UI", "Paths\\screenshotPath");
        remove("UI", "Paths\\recentFiles");
        settings.RemoveArray("UI", "GameList\\favorites");
        const auto set = [&settings](std::string_view section, const std::string& key,
                                     std::string_view value) {
            settings.Set(section, key, value);
            settings.Set(section, key + "\\default", "false");
        };
        set("UI", "fullscreen", "true");
        set("Miscellaneous", "check_for_update_on_start", "false");

        std::error_code error;
        Import::MakeFolders(there.config, error);
        error = Import::WriteText(to, settings.Text());
        return !error || Failed(to);
    }

    /// Another computer can have other graphics cards.
    void CleanGameSettings() const {
        for (const Item& item : plan.items) {
            if (item.kind != Kind::GameSettings || item.state != State::Done) {
                continue;
            }
            Import::Ini settings = Import::ReadIni(item.to);
            for (const char* const mark : {"", "\\default", "\\use_global"}) {
                settings.Remove("Renderer", std::string{"physical_device"} + mark);
            }
            Import::WriteText(item.to, settings.Text());
        }
    }

    void SetIcon() const {
        // Not all functions of Windows for this take the mark of long paths, so it stays away
        // where it can
        const fs::path plain = request.folder / program.filename();
        const bool is_short = plain.native().size() < 260;
        if (request.icon.empty() || SetProgramIcon(is_short ? plain : program, request.icon)) {
            return;
        }
        // Whatever has happened to the file, this one starts
        std::error_code error;
        fs::copy_file(Import::Root(request.program), program, fs::copy_options::overwrite_existing,
                      error);
    }

    bool Copy() {
        Import::RunOptions run;
        run.space_of = options.space_of;
        run.fail_write = options.fail_write;
        run.progress = [this](const Import::Progress& progress) {
            return !options.progress || options.progress(progress.done, progress.total);
        };
        Import::Outcome outcome = Import::Run(plan, ALL, run);
        result.problems = std::move(outcome.problems);
        result.stopped = outcome.stopped;
        result.shortage = outcome.shortage;
        return !outcome.stopped && !outcome.shortage && !outcome.drive_full &&
               std::ranges::none_of(plan.items, [](const Item& item) {
                   return item.state == State::Failed || item.state == State::Shared;
               });
    }

    /// Nothing was in the folder before, so all of this is what we have put there.
    void RemoveNew(bool made_folder) const {
        std::vector<fs::path> names{FromText(FILE_NAME), FromText(NOTE_FILE),
                                    FromText(USER_FOLDER)};
        for (const Item& item : plan.items) {
            if (const fs::path name = item.to.lexically_relative(folder); !name.empty()) {
                names.push_back(*name.begin());
            }
        }
        std::error_code error;
        for (const fs::path& name : names) {
            if (name != ".." && name != ".") {
                fs::remove_all(folder / name, error);
            }
        }
        if (made_folder) {
            fs::remove(folder, error); // Only if it is empty
        }
    }

    const Request& request;
    const Options& options;
    const fs::path folder;
    const fs::path game;
    const Import::Folders there;
    const Game before; ///< What the folder holds already, or number 0
    Import::Plan plan;
    fs::path installed; ///< Where the game is on the SD card, if it is installed
    fs::path file;      ///< Of the game in the new folder
    fs::path program;
    std::vector<fs::path> old; ///< Makes room for something newer
    Result result;
};

} // Anonymous namespace

std::string FileName(std::string_view name) {
    std::string text;
    std::size_t letters = 0;
    for (const char letter : name) {
        // Only the first byte of a letter in UTF-8 counts
        if ((letter & 0xC0) != 0x80 && ++letters > MOST_LETTERS) {
            break;
        }
        if (letter == ':') {
            text += " -";
        } else if (static_cast<unsigned char>(letter) < 0x20 || letter == 0x7F ||
                   std::string_view{"\"/\\|"}.find(letter) != std::string_view::npos) {
            text += ' ';
        } else if (std::string_view{"<>?*"}.find(letter) == std::string_view::npos) {
            text += letter;
        }
    }
    // One space at most, and none at the ends. Windows takes no dot at the end either.
    text.erase(
        std::ranges::unique(text, [](char a, char b) { return a == ' ' && b == ' '; }).begin(),
        text.end());
    text.erase(0, std::min(text.find_first_not_of(" ."), text.size()));
    text.erase(text.find_last_not_of(" .") + 1);

    static constexpr std::array<std::string_view, 4> reserved{"con", "prn", "aux", "nul"};
    const std::string start = Lower(text.substr(0, text.find('.')));
    const bool is_port =
        start.size() == 4 && (start.starts_with("com") || start.starts_with("lpt"));
    if (is_port || std::ranges::find(reserved, start) != reserved.end()) {
        text = "Game " + text;
    }
    return text.empty() ? "Game" : text;
}

bool IsThereAlready(const Request& request) {
    const auto game = Read(Import::Root(request.folder));
    return game && game->title_id == request.title_id;
}

Hindrance FindHindrance(const Request& request) {
    const fs::path folder = Import::Root(request.folder);
    if (!IsThere(Import::Root(request.game))) {
        return Hindrance::NoGame;
    }
    if (!IsThere(Import::Root(request.library))) {
        return Hindrance::NoCode;
    }
    const Import::Folders ours = Import::Rooted(request.ours);
    const Import::Folders program{Import::Root(request.program).parent_path(), {}, {}, {}};
    if (Import::IsInside(folder, ours) || Import::IsInside(folder, program)) {
        return Hindrance::InsideOurs;
    }
    if (IsTooLong(request.folder)) {
        return Hindrance::TooLong;
    }
    if (!IsThereAlready(request)) {
        std::error_code error;
        const bool is_free =
            !IsThere(folder) || (Import::IsFolder(folder) && fs::is_empty(folder, error) && !error);
        return is_free ? Hindrance::None : Hindrance::NotEmpty;
    }
    const std::string name = Read(folder)->name;
    if (IsInUse(folder / ProgramName(name, request.program))) {
        return Hindrance::IsRunning;
    }
    return Hindrance::None;
}

Result Export(const Request& request, const Options& options) {
    return Exporter(request, options).Run();
}

} // namespace Fusion::Standalone
