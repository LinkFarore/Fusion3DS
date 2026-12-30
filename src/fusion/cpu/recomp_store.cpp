// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <mutex>
#include <set>
#include <sstream>
#include <system_error>
#include <unordered_map>
#include <vector>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/logging/log.h"
#include "core/file_sys/ncch_container.h"
#include "core/hle/service/am/am.h"
#include "core/hle/service/fs/archive.h"
#include "core/loader/loader.h"
#include "fusion/cpu/recomp_library.h"
#include "fusion/cpu/recomp_store.h"

namespace Fusion::Recomp {

namespace {

#ifdef _WIN32
constexpr const char* LibraryExtension = "dll";
#elif defined(__APPLE__)
constexpr const char* LibraryExtension = "dylib";
#else
constexpr const char* LibraryExtension = "so";
#endif

std::mutex store_mutex;
std::string override_path;
std::string library_directory;
std::unordered_map<u64, std::weak_ptr<Library>> open_libraries;
std::atomic_bool enabled = true;

std::string PathFor(u64 title_id) {
    return !override_path.empty()
               ? override_path
               : LibraryDirectory() + fmt::format("{:016X}.{}", title_id, LibraryExtension);
}

/// The path as FileUtil takes it. On Android it looks in the player's folder of saves, unless the
/// path begins with an exclamation mark.
std::string Direct(const std::string& path) {
#ifdef ANDROID
    return '!' + path;
#else
    return path;
#endif
}

/// Deletes a library, or returns false when a game still runs on it. FileUtil::Delete would only
/// give that one another name on Windows, and it would stay for good.
bool DeleteUnused(const std::string& path) {
    std::error_code error;
    std::filesystem::remove(reinterpret_cast<const char8_t*>(path.c_str()), error);
    return !error;
}

/// The recompiler moves a library that is in use out of the way instead of replacing it. Deletes
/// the ones nothing uses any more.
void DeleteReplaced(const std::string& path) {
    for (int i = 0; i <= 16; ++i) {
        DeleteUnused(fmt::format("{}.old{}", path, i));
    }
}

/// The code an installed update runs, or nothing when the title has no update. It is without the
/// player's patch, which `container` can put in.
std::vector<u8> ReadUpdateCode(u64 title_id, std::unique_ptr<FileSys::NCCHContainer>& container) {
    constexpr u64 ApplicationHigh = 0x00040000;
    constexpr u64 UpdateHigh = 0x0004000E;
    std::vector<u8> code;
    if ((title_id >> 32) != ApplicationHigh) {
        return code;
    }
    const std::string path = Service::AM::GetTitleContentPath(
        Service::FS::MediaType::SDMC, (UpdateHigh << 32) | (title_id & 0xFFFFFFFF));
    if (!FileUtil::Exists(path)) {
        return code;
    }
    container = std::make_unique<FileSys::NCCHContainer>(path);
    if (container->LoadSectionExeFS(".code", code) != Loader::ResultStatus::Success) {
        code.clear();
    }
    return code;
}

/// Whether one of two files was written after the other. No if one is missing.
bool IsNewer(const std::string& path, const std::string& than) {
    std::error_code error, other_error;
    const auto written =
        std::filesystem::last_write_time(reinterpret_cast<const char8_t*>(path.c_str()), error);
    const auto other_written = std::filesystem::last_write_time(
        reinterpret_cast<const char8_t*>(than.c_str()), other_error);
    return !error && !other_error && written > other_written;
}

/// Where the recompiler notes which generation of its code a library is.
std::string MadePath(u64 title_id) {
    return LibraryDirectory() + fmt::format("{:016X}.made", title_id);
}

/// Where the last start of a title notes that it could not use the library.
std::string RefusedPath(u64 title_id) {
    return LibraryDirectory() + fmt::format("{:016X}.refused", title_id);
}

/// Where it is noted that only the player starts a title's recompile.
std::string LeftToPlayerPath(u64 title_id) {
    return LibraryDirectory() + fmt::format("{:016X}.byhand", title_id);
}

/// Notes for the page of the game whether a start could use the library that the title has.
void NoteStart(u64 title_id, Refusal refusal) {
    {
        std::scoped_lock lock{store_mutex};
        if (!override_path.empty()) {
            return;
        }
    }
    const std::string path = RefusedPath(title_id);
    DeleteUnused(path);
    if (refusal != Refusal::None) {
        FileUtil::WriteStringToFile(true, Direct(path),
                                    fmt::format("{}\n", static_cast<int>(refusal)));
    }
}

/// 0.2.0 made every file in the folder read-only on Android, not only the libraries.
void AllowWriting(const std::string& path) {
    std::error_code error;
    std::filesystem::permissions(reinterpret_cast<const char8_t*>(path.c_str()),
                                 std::filesystem::perms::owner_write,
                                 std::filesystem::perm_options::add, error);
}

} // namespace

std::string LibraryDirectory() {
    if (!library_directory.empty()) {
        return library_directory;
    }
    return FileUtil::GetUserPath(FileUtil::UserPath::UserDir) + "recompiled/";
}

void SetLibraryDirectory(std::string path) {
    std::scoped_lock lock{store_mutex};
    library_directory = std::move(path);
}

void SetLibraryOverride(std::string path) {
    std::scoped_lock lock{store_mutex};
    override_path = std::move(path);
}

bool IsEnabled() {
    return enabled;
}

void SetEnabled(bool enabled_) {
    enabled = enabled_;
}

bool HasLibrary(u64 title_id) {
    return FileUtil::Exists(Direct(LibraryPath(title_id)));
}

bool IsLibraryOld(u64 title_id) {
    if (!HasLibrary(title_id)) {
        return false;
    }
    // The recompiler leaves this small file next to the library since generation 7
    std::string text;
    FileUtil::ReadFileToString(true, Direct(MadePath(title_id)), text);
    // 0.2.0 on the same folder replaces the library and leaves the file as it is
    return std::strtoul(text.c_str(), nullptr, 10) < Generation ||
           IsNewer(LibraryPath(title_id), MadePath(title_id));
}

Refusal WhyRefused(u64 title_id) {
    const std::string path = RefusedPath(title_id);
    // A library that was made since then has not been tried yet
    if (!HasLibrary(title_id) || !FileUtil::Exists(Direct(path)) ||
        IsNewer(LibraryPath(title_id), path)) {
        return Refusal::None;
    }
    std::string text;
    FileUtil::ReadFileToString(true, Direct(path), text);
    return std::strtoul(text.c_str(), nullptr, 10) == static_cast<unsigned long>(Refusal::Mod)
               ? Refusal::Mod
               : Refusal::DoesNotFit;
}

std::string LibraryPath(u64 title_id) {
    std::scoped_lock lock{store_mutex};
    return PathFor(title_id);
}

bool CanBeMadeByItself(u64 title_id) {
    constexpr u64 ApplicationHigh = 0x00040000;
    if (!enabled || (title_id >> 32) != ApplicationHigh ||
        (HasLibrary(title_id) && WhyRefused(title_id) != Refusal::DoesNotFit)) {
        return false;
    }
    const std::string path = LeftToPlayerPath(title_id);
    return !FileUtil::Exists(Direct(path)) || IsNewer(LibraryPath(title_id), path);
}

void LeaveToPlayer(u64 title_id) {
    const std::string path = LeftToPlayerPath(title_id);
    FileUtil::CreateFullPath(Direct(path));
    FileUtil::WriteStringToFile(true, Direct(path), "");
}

bool DeleteLibrary(u64 title_id) {
    std::scoped_lock lock{store_mutex};
    const std::string path = PathFor(title_id);
    DeleteReplaced(path);
    if (!DeleteUnused(path)) {
        return false;
    }
    DeleteUnused(MadePath(title_id));
    DeleteUnused(RefusedPath(title_id));
    LeaveToPlayer(title_id);
    return true;
}

bool ShouldRun(u64 title_id, Loader::AppLoader& loader) {
    if (!enabled || !HasLibrary(title_id)) {
        return false;
    }
    const auto library = OpenForTitle(title_id);
    if (!library) {
        NoteStart(title_id, Refusal::DoesNotFit);
        return false;
    }
    std::unique_ptr<FileSys::NCCHContainer> update;
    std::vector<u8> code = ReadUpdateCode(title_id, update);
    const bool is_updated = !code.empty();
    if (!is_updated && loader.ReadCode(code) != Loader::ResultStatus::Success) {
        // The check while the game runs still finds what does not match.
        NoteStart(title_id, Refusal::None);
        return true;
    }
    const std::vector<u8> own_code = code;
    const Loader::ModdedCode modded = is_updated ? update->PatchCode(code) : loader.PatchCode(code);
    const auto fits = [&library](u32 stale) { return stale <= library->FunctionCount() / 4; };
    const u32 stale = library->CountStale(code);
    if (!fits(stale)) {
        // A small patch is not the reason when the code does not fit without it either, because
        // the game got an update since it was recompiled.
        const bool is_mod =
            modded == Loader::ModdedCode::Whole ||
            (modded == Loader::ModdedCode::Patched && fits(library->CountStale(own_code)));
        LOG_WARNING(
            Core_ARM11,
            "{} of {} recompiled functions of {:016X} do not match the game's code{}. It runs "
            "without them{}",
            stale, library->FunctionCount(), title_id, is_mod ? ", which a mod changes" : "",
            is_mod ? "" : " until it is recompiled");
        NoteStart(title_id, is_mod ? Refusal::Mod : Refusal::DoesNotFit);
        return false;
    }
    NoteStart(title_id, Refusal::None);
    return true;
}

void SaveHints(u64 title_id, const std::unordered_map<u32, u64>& missed) {
    std::scoped_lock lock{store_mutex};
    if (missed.empty() || !override_path.empty()) {
        return;
    }
    const std::string path = LibraryDirectory() + fmt::format("{:016X}.hints", title_id);
    std::set<u32> addresses;
    std::string text;
    FileUtil::ReadFileToString(true, Direct(path), text);
    std::istringstream lines{text};
    for (std::string line; std::getline(lines, line);) {
        if (const u32 address = static_cast<u32>(std::strtoul(line.c_str(), nullptr, 16))) {
            addresses.insert(address);
        }
    }
    const std::size_t known = addresses.size();
    for (const auto& [address, count] : missed) {
        addresses.insert(address);
    }
    if (addresses.size() == known) {
        return;
    }
    text.clear();
    for (const u32 address : addresses) {
        text += fmt::format("{:08X}\n", address);
    }
    AllowWriting(path);
    FileUtil::WriteStringToFile(true, Direct(path), text);
}

std::shared_ptr<Library> OpenForTitle(u64 title_id) {
    std::scoped_lock lock{store_mutex};
    if (auto library = open_libraries[title_id].lock()) {
        return library;
    }
    const std::string path = PathFor(title_id);
    if (!FileUtil::Exists(Direct(path))) {
        LOG_INFO(Core_ARM11, "Title {:016X} has no recompiled code yet", title_id);
        return nullptr;
    }
    if (override_path.empty()) {
        DeleteReplaced(path);
    }
    std::string error;
    auto library = Library::Open(path, error);
    if (!library) {
        LOG_ERROR(Core_ARM11, "The recompiled code for {:016X} was not used, {}", title_id, error);
        return nullptr;
    }
    LOG_INFO(Core_ARM11, "Recompiled code for {:016X}: {} functions, {} modules", title_id,
             library->FunctionCount(), library->ModuleCount());
    open_libraries[title_id] = library;
    return library;
}

} // namespace Fusion::Recomp
