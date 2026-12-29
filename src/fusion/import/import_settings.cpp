// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include "fusion/import/import_settings.h"

namespace Fusion::Import {

namespace {

constexpr std::string_view DefaultMark = "\\default";
constexpr std::string_view GlobalMark = "\\use_global";

/// The section and the array of the folders with games
constexpr std::string_view FolderSection = "UI";
constexpr std::string_view FolderArray = "Paths\\gamedirs";

struct Rule {
    std::string_view section;
    std::string_view key; ///< Empty: all. With a "\" at the end: all that begin like this
    u32 part;
};

/// All that can come over. A name that is not here stays behind.
constexpr std::array Rules{
    Rule{"Controls", "", ControlSettings},
    Rule{"UI", "Shortcuts\\", ControlSettings},
    Rule{"Renderer", "", PictureSettings},
    Rule{"Layout", "", PictureSettings},
    Rule{"Audio", "", PictureSettings},
    Rule{"Utility", "custom_textures", PictureSettings},
    Rule{"Utility", "preload_textures", PictureSettings},
    Rule{"Utility", "async_custom_loading", PictureSettings},
    Rule{"Core", "", OtherSettings},
    Rule{"System", "", OtherSettings},
    Rule{"Camera", "", OtherSettings},
    Rule{"VideoDumping", "", OtherSettings},
    Rule{"Data%20Storage", "use_virtual_sd", OtherSettings},
    Rule{"Data%20Storage", "compress_cia_installs", OtherSettings},
    Rule{"Data%20Storage", "async_fs_operations", OtherSettings},
    Rule{"Miscellaneous", "enable_gamemode", OtherSettings},
    Rule{"UI", "enable_discord_presence", OtherSettings},
    Rule{"UI", "screenshot_resolution_factor", OtherSettings},
    Rule{"UI", "singleWindowMode", OtherSettings},
    Rule{"UI", "confirmClose", OtherSettings},
    Rule{"UI", "saveStateWarning", OtherSettings},
    Rule{"UI", "pauseWhenInBackground", OtherSettings},
    Rule{"UI", "muteWhenInBackground", OtherSettings},
    Rule{"UI", "hideInactiveMouse", OtherSettings},
    Rule{"UI", "useOnScreenSoftwareKeyboard", OtherSettings},
    Rule{"UI", "Paths\\language", OtherSettings},
    Rule{"UI", "Paths\\screenshotPath", OtherSettings},
    Rule{"UI", "Paths\\recentFiles", OtherSettings},
    Rule{"UI", "GameList\\favorites\\", OtherSettings},
    Rule{"UI", "GameList\\iconSize", OtherSettings},
    Rule{"UI", "GameList\\row1", OtherSettings},
    Rule{"UI", "GameList\\row2", OtherSettings},
    Rule{"UI", "GameList\\hideNoIcon", OtherSettings},
    Rule{"UI", "GameList\\singleLineMode", OtherSettings},
    Rule{"UI", "GameList\\show_compat_column", OtherSettings},
    Rule{"UI", "GameList\\show_region_column", OtherSettings},
    Rule{"UI", "GameList\\show_type_column", OtherSettings},
    Rule{"UI", "GameList\\show_size_column", OtherSettings},
    Rule{"UI", "GameList\\show_play_time_column", OtherSettings},
    Rule{"UI", "Paths\\gamedirs\\", GameFolders},
};

struct Array {
    std::string_view section;
    std::string_view name;
    u32 part;
};

/// Lists of any length. Ours goes as a whole before theirs comes, or both would be mixed.
constexpr std::array Arrays{
    Array{"Controls", "profiles", ControlSettings},
    Array{"Controls", "touch_from_button_maps", ControlSettings},
    Array{"UI", "GameList\\favorites", OtherSettings},
};

/// QtConfig marks these as changed even if nobody has touched them, because the default that it
/// writes is not the one that it reads. The language is taken from the system at the first start.
constexpr std::array<std::string_view, 4> AlwaysMarked{"controller_hotkey_maptype", "input_maptype",
                                                       "name", "language"};

std::string_view Trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) {
        return {};
    }
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

/// The key without the mark that says something about another line
std::string_view Plain(std::string_view key) {
    for (const std::string_view mark : {DefaultMark, GlobalMark}) {
        if (key.ends_with(mark)) {
            return key.substr(0, key.size() - mark.size());
        }
    }
    return key;
}

void AppendUtf8(std::string& text, u32 letter) {
    if (letter < 0x80) {
        text += static_cast<char>(letter);
    } else if (letter < 0x800) {
        text += static_cast<char>(0xC0 | (letter >> 6));
        text += static_cast<char>(0x80 | (letter & 0x3F));
    } else if (letter < 0x10000) {
        text += static_cast<char>(0xE0 | (letter >> 12));
        text += static_cast<char>(0x80 | ((letter >> 6) & 0x3F));
        text += static_cast<char>(0x80 | (letter & 0x3F));
    } else {
        text += static_cast<char>(0xF0 | (letter >> 18));
        text += static_cast<char>(0x80 | ((letter >> 12) & 0x3F));
        text += static_cast<char>(0x80 | ((letter >> 6) & 0x3F));
        text += static_cast<char>(0x80 | (letter & 0x3F));
    }
}

int HexDigit(char letter) {
    if (letter >= '0' && letter <= '9') {
        return letter - '0';
    }
    if (letter >= 'a' && letter <= 'f') {
        return letter - 'a' + 10;
    }
    if (letter >= 'A' && letter <= 'F') {
        return letter - 'A' + 10;
    }
    return -1;
}

/// One way to write a path, to compare it: "/" between folders and none at the end. Letters count
/// the same in both sizes. This can only take more for the same folder, never less.
std::string Same(std::string_view path) {
    std::string text;
    for (const char letter : path) {
        const char next = letter == '\\' ? '/' : letter;
        if (next == '/' && !text.empty() && text.back() == '/') {
            continue;
        }
        text += static_cast<char>(std::tolower(static_cast<unsigned char>(next)));
    }
    while (text.size() > 1 && text.back() == '/') {
        text.pop_back();
    }
    return text;
}

/// Whether a value names one of the folders or something in them, also in the middle of its text.
bool LeadsInto(std::string_view value, const Forbidden& never) {
    for (const std::string& text : Ini::Decode(value)) {
        const std::string there = Same(text);
        for (const std::string& folder : never.folders) {
            const std::string wanted = Same(folder);
            if (wanted.size() < 2) {
                continue;
            }
            for (auto at = there.find(wanted); at != std::string::npos;
                 at = there.find(wanted, at + 1)) {
                // The end of the name, so that "Azahar games" is not "Azahar"
                const std::size_t end = at + wanted.size();
                constexpr std::string_view after = "/,:;|$\"'";
                if (end == there.size() || after.find(there[end]) != std::string_view::npos) {
                    return true;
                }
            }
        }
        if (never.is_inside && never.is_inside(text)) {
            return true;
        }
    }
    return false;
}

struct Folder {
    std::string path; ///< As in the file
    std::string deep_scan;
    std::string expanded;
};

std::vector<Folder> ReadFolders(const Ini& ini) {
    std::vector<Folder> folders;
    const auto key = [](std::size_t number, std::string_view name) {
        return std::string{FolderArray} + '\\' + std::to_string(number) + '\\' + std::string{name};
    };
    const std::string* const size = ini.Find(FolderSection, std::string{FolderArray} + "\\size");
    const std::size_t count =
        size ? std::strtoul(size->c_str(), nullptr, 10) : static_cast<std::size_t>(0);
    for (std::size_t number = 1; number <= std::min<std::size_t>(count, 10000); ++number) {
        const std::string* const path = ini.Find(FolderSection, key(number, "path"));
        if (!path) {
            continue;
        }
        const auto value = [&](std::string_view name, bool otherwise) -> std::string {
            const std::string* const found = ini.Find(FolderSection, key(number, name));
            const std::string* const is_default =
                ini.Find(FolderSection, key(number, std::string{name} + std::string{DefaultMark}));
            if (!found || (is_default && *is_default == "true")) {
                return otherwise ? "true" : "false";
            }
            return *found;
        };
        folders.push_back({*path, value("deep_scan", false), value("expanded", true)});
    }
    if (count == 0) {
        // Older versions had only one
        const std::string* const path = ini.Find(FolderSection, "Paths\\gameListRootDir");
        if (path && *path != "." && !path->empty()) {
            const std::string* const deep = ini.Find(FolderSection, "Paths\\gameListDeepScan");
            folders.push_back({*path, deep ? *deep : "false", "true"});
        }
    }
    return folders;
}

std::string TextOf(std::string_view value) {
    const auto texts = Ini::Decode(value);
    // A path with a comma is always in quotes, so it is one text
    return texts.empty() ? std::string{} : texts.front();
}

bool Has(const std::vector<Folder>& folders, const std::string& path) {
    return std::ranges::any_of(
        folders, [&path](const Folder& folder) { return Same(TextOf(folder.path)) == Same(path); });
}

/// The lists that the emulator makes itself
bool IsBuiltIn(std::string_view path) {
    return path == "INSTALLED" || path == "SYSTEM";
}

} // Anonymous namespace

Ini Ini::Parse(std::string_view text) {
    if (text.starts_with("\xEF\xBB\xBF")) {
        text.remove_prefix(3);
    }
    Ini ini;
    std::string section = "General";
    while (!text.empty()) {
        const auto end = std::min(text.find('\n'), text.size());
        const std::string_view line = Trim(text.substr(0, end));
        text.remove_prefix(std::min(end + 1, text.size()));
        if (line.empty() || line.front() == ';' || line.front() == '#') {
            continue;
        }
        if (line.front() == '[') {
            section = Trim(line.substr(1, line.find(']') - 1));
            continue;
        }
        const auto equals = line.find('=');
        if (equals == std::string_view::npos || equals == 0) {
            continue;
        }
        ini.Set(section, Trim(line.substr(0, equals)), Trim(line.substr(equals + 1)));
    }
    return ini;
}

std::string Ini::Text() const {
    std::string text;
    for (const Section& section : sections) {
        if (section.lines.empty()) {
            continue;
        }
        if (!text.empty()) {
            text += '\n';
        }
        text += '[' + section.name + "]\n";
        for (const auto& [key, value] : section.lines) {
            text += key + '=' + value + '\n';
        }
    }
    return text;
}

Ini::Section* Ini::FindSection(std::string_view name) {
    const auto it = std::ranges::find(sections, name, &Section::name);
    return it == sections.end() ? nullptr : &*it;
}

const Ini::Section* Ini::FindSection(std::string_view name) const {
    const auto it = std::ranges::find(sections, name, &Section::name);
    return it == sections.end() ? nullptr : &*it;
}

const std::string* Ini::Find(std::string_view section, std::string_view key) const {
    if (const Section* const lines = FindSection(section)) {
        const auto it = std::ranges::find(lines->lines, key, &Lines::value_type::first);
        if (it != lines->lines.end()) {
            return &it->second;
        }
    }
    return nullptr;
}

bool Ini::IsTrue(std::string_view section, std::string_view key) const {
    const std::string* const value = Find(section, key);
    const std::string* const is_default =
        Find(section, std::string{key} + std::string{DefaultMark});
    return value && *value == "true" && !(is_default && *is_default == "true");
}

void Ini::Set(std::string_view section, std::string_view key, std::string_view value) {
    Section* lines = FindSection(section);
    if (!lines) {
        lines = &sections.emplace_back(Section{std::string{section}, {}});
    }
    const auto it = std::ranges::find(lines->lines, key, &Lines::value_type::first);
    if (it != lines->lines.end()) {
        it->second = value;
    } else {
        lines->lines.emplace_back(key, value);
    }
}

void Ini::Remove(std::string_view section, std::string_view key) {
    if (Section* const lines = FindSection(section)) {
        std::erase_if(lines->lines, [key](const auto& line) { return line.first == key; });
    }
}

void Ini::RemoveArray(std::string_view section, std::string_view array) {
    if (Section* const lines = FindSection(section)) {
        std::erase_if(lines->lines, [array](const auto& line) {
            return line.first.size() > array.size() && line.first.starts_with(array) &&
                   line.first[array.size()] == '\\';
        });
    }
}

std::vector<std::string> Ini::Decode(std::string_view value) {
    std::vector<std::string> texts(1);
    bool quoted = false;
    u32 high = 0; // The first half of a letter that takes two
    std::size_t kept = 0;
    for (std::size_t at = 0; at < value.size();) {
        const char letter = value[at++];
        std::string& text = texts.back();
        if (letter == '"') {
            quoted = !quoted;
            kept = text.size();
        } else if (letter == ',' && !quoted) {
            while (text.size() > kept && (text.back() == ' ' || text.back() == '\t')) {
                text.pop_back();
            }
            texts.emplace_back();
            kept = 0;
        } else if ((letter == ' ' || letter == '\t') && !quoted && text.empty()) {
            continue; // Before the text
        } else if (letter == '\\' && at < value.size()) {
            const char escaped = value[at++];
            if (escaped == 'x') {
                u32 code = 0;
                while (at < value.size() && HexDigit(value[at]) >= 0) {
                    code = (code << 4) | static_cast<u32>(HexDigit(value[at++]));
                }
                code &= 0xFFFF;
                if (code >= 0xD800 && code < 0xDC00) {
                    high = code;
                } else if (code >= 0xDC00 && code < 0xE000) {
                    if (high != 0) {
                        AppendUtf8(text, 0x10000 + ((high - 0xD800) << 10) + (code - 0xDC00));
                    }
                    high = 0;
                } else {
                    AppendUtf8(text, code);
                }
            } else if (escaped >= '0' && escaped <= '7') {
                u32 code = static_cast<u32>(escaped - '0');
                while (at < value.size() && value[at] >= '0' && value[at] <= '7') {
                    code = (code << 3) | static_cast<u32>(value[at++] - '0');
                }
                AppendUtf8(text, code & 0xFFFF);
            } else {
                static constexpr std::string_view names = "abfnrtv";
                static constexpr std::string_view codes = "\a\b\f\n\r\t\v";
                const auto name = names.find(escaped);
                text += name == std::string_view::npos ? escaped : codes[name];
            }
            kept = text.size();
        } else {
            text += letter;
        }
    }
    return texts;
}

u32 PartOf(std::string_view section, std::string_view key) {
    const std::string_view plain = Plain(key);
    for (const Rule& rule : Rules) {
        if (rule.section != section) {
            continue;
        }
        if (rule.key.empty() || plain == rule.key ||
            (rule.key.ends_with('\\') && plain.starts_with(rule.key))) {
            return rule.part;
        }
    }
    return 0;
}

SettingsContents LookAtSettings(const Ini& ours, const Ini& theirs, const Forbidden& never) {
    SettingsContents contents;
    for (const auto& section : theirs.Sections()) {
        for (const auto& [key, value] : section.lines) {
            contents.parts |= PartOf(section.name, key) & ~GameFolders;
        }
    }
    const std::vector<Folder> our_folders = ReadFolders(ours);
    for (const Folder& folder : ReadFolders(theirs)) {
        std::string path = TextOf(folder.path);
        if (!path.empty() && !IsBuiltIn(path) && !Has(our_folders, path)) {
            auto& list =
                LeadsInto(folder.path, never) ? contents.left_folders : contents.game_folders;
            list.push_back(std::move(path));
        }
    }
    if (!contents.game_folders.empty()) {
        contents.parts |= GameFolders;
    }
    return contents;
}

std::vector<std::string> MergeSettings(Ini& ours, const Ini& theirs, u32 parts,
                                       const Forbidden& never) {
    std::vector<std::string> left_out;
    for (const Array& array : Arrays) {
        if ((parts & array.part) &&
            theirs.Find(array.section, std::string{array.name} + "\\size")) {
            ours.RemoveArray(array.section, array.name);
        }
    }
    for (const auto& section : theirs.Sections()) {
        for (const auto& [key, value] : section.lines) {
            const u32 part = PartOf(section.name, key);
            if (part == GameFolders || !(parts & part)) {
                continue;
            }
            if (LeadsInto(value, never)) {
                left_out.push_back(key);
                continue;
            }
            const std::string_view plain = Plain(key);
            if (plain != key) {
                // It says something about a line, so it goes with that one
                const std::string* const line = theirs.Find(section.name, plain);
                if (!line || LeadsInto(*line, never)) {
                    continue;
                }
            } else {
                // A mark of ours would make this line worthless
                ours.Remove(section.name, key + std::string{DefaultMark});
            }
            ours.Set(section.name, key, value);
        }
    }

    if (parts & GameFolders) {
        std::vector<Folder> folders = ReadFolders(ours);
        const std::size_t before = folders.size();
        for (Folder& folder : ReadFolders(theirs)) {
            const std::string path = TextOf(folder.path);
            if (path.empty() || (IsBuiltIn(path) && before != 0)) {
                continue;
            }
            if (LeadsInto(folder.path, never)) {
                left_out.push_back(path);
                continue;
            }
            if (!Has(folders, path)) {
                folders.push_back(std::move(folder));
            }
        }
        if (folders.size() != before) {
            ours.RemoveArray(FolderSection, FolderArray);
            for (std::size_t i = 0; i < folders.size(); ++i) {
                const std::string start =
                    std::string{FolderArray} + '\\' + std::to_string(i + 1) + '\\';
                ours.Set(FolderSection, start + "path", folders[i].path);
                ours.Set(FolderSection, start + "deep_scan", folders[i].deep_scan);
                ours.Set(FolderSection, start + "expanded", folders[i].expanded);
            }
            ours.Set(FolderSection, std::string{FolderArray} + "\\size",
                     std::to_string(folders.size()));
        }
    }
    return left_out;
}

std::string FilterGameSettings(std::string_view theirs, const Forbidden& never) {
    Ini ours;
    MergeSettings(ours, Ini::Parse(theirs), AllSettings & ~GameFolders, never);
    return ours.Text();
}

bool HasOwnSettings(const Ini& ours) {
    for (const auto& section : ours.Sections()) {
        for (const auto& [key, value] : section.lines) {
            const u32 part = PartOf(section.name, key) & ~GameFolders;
            if (part != 0 && key == "GameList\\favorites\\size" && value != "0") {
                return true; // Lists have no mark
            }
            if (part == 0 || !key.ends_with(DefaultMark) || value != "false") {
                continue;
            }
            std::string_view name = Plain(key);
            name.remove_prefix(name.rfind('\\') + 1); // npos + 1 is 0
            if (std::ranges::find(AlwaysMarked, name) == AlwaysMarked.end()) {
                return true;
            }
        }
    }
    return false;
}

std::optional<StorageFolders> CustomStorage(const Ini& theirs) {
    constexpr std::string_view section = "Data%20Storage";
    if (!theirs.IsTrue(section, "use_custom_storage")) {
        return std::nullopt;
    }
    StorageFolders folders;
    if (const std::string* const value = theirs.Find(section, "sdmc_directory")) {
        folders.sdmc = TextOf(*value);
    }
    if (const std::string* const value = theirs.Find(section, "nand_directory")) {
        folders.nand = TextOf(*value);
    }
    return folders;
}

} // namespace Fusion::Import
