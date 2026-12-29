// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "common/common_types.h"

/// What of another emulator's qt-config.ini is good for us. Works on the text of the files, because
/// opening the other one with QSettings could write to its folder.
namespace Fusion::Import {

/// The lines of a file that QSettings has written. Names and values stay as they are in the file.
class Ini {
public:
    static Ini Parse(std::string_view text);
    std::string Text() const;

    const std::string* Find(std::string_view section, std::string_view key) const;
    /// Whether it is there and not marked as a default
    bool IsTrue(std::string_view section, std::string_view key) const;
    void Set(std::string_view section, std::string_view key, std::string_view value);
    void Remove(std::string_view section, std::string_view key);
    /// Everything of an array, such as "profiles" with its "profiles\1\name"
    void RemoveArray(std::string_view section, std::string_view array);

    using Lines = std::vector<std::pair<std::string, std::string>>;
    struct Section {
        std::string name;
        Lines lines;
    };
    const std::vector<Section>& Sections() const {
        return sections;
    }

    /// The text that a value stands for, or the texts of a list.
    static std::vector<std::string> Decode(std::string_view value);

private:
    Section* FindSection(std::string_view name);
    const Section* FindSection(std::string_view name) const;

    std::vector<Section> sections;
};

/// Parts of the settings that can come over. Everything else always stays behind: user folders,
/// accounts and rooms, the place of the windows, updates, logs and debugging.
enum SettingsPart : u32 {
    ControlSettings = 1 << 0, ///< Input profiles and hotkeys
    PictureSettings = 1 << 1, ///< Graphics, layout, sound and texture packs
    OtherSettings = 1 << 2,   ///< System, camera, language, favorites and the like
    GameFolders = 1 << 3,     ///< Added to ours
    AllSettings = ControlSettings | PictureSettings | OtherSettings | GameFolders,
};

/// To which part a line belongs. 0: to none.
u32 PartOf(std::string_view section, std::string_view key);

/// The folders that no setting of ours may lead into.
struct Forbidden {
    std::vector<std::string> folders;
    /// Whether a path leads into one of them although it has another name, because of a link. Can
    /// be empty.
    std::function<bool(const std::string&)> is_inside;
};

struct SettingsContents {
    u32 parts = 0;                         ///< Those that hold anything
    std::vector<std::string> game_folders; ///< Those that we do not have
    /// Those that we do not have and that stay behind, because they are in a folder of `never`
    std::vector<std::string> left_folders;
};
SettingsContents LookAtSettings(const Ini& ours, const Ini& theirs, const Forbidden& never);

/// Changes ours, as far as the chosen parts go. Lines that lead into a folder of `never` are left
/// out, and their keys are returned.
std::vector<std::string> MergeSettings(Ini& ours, const Ini& theirs, u32 parts,
                                       const Forbidden& never);

/// The settings of a single game, without what must not come over. Empty: there is nothing.
std::string FilterGameSettings(std::string_view theirs, const Forbidden& never);

/// Whether the player has changed any setting that can come over. The folders with games do not
/// count, because theirs are only added, and neither does the language, which only the caller can
/// compare with that of the system.
bool HasOwnSettings(const Ini& ours);

struct StorageFolders {
    std::string sdmc;
    std::string nand;
};
/// Where saves are, if the player has moved them away from the user folder.
std::optional<StorageFolders> CustomStorage(const Ini& theirs);

} // namespace Fusion::Import
