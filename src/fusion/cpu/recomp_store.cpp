// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <atomic>
#include <cstdlib>
#include <filesystem>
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

/// The code an installed update runs, or nothing when the title has no update.
std::vector<u8> ReadUpdateCode(u64 title_id) {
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
    FileSys::NCCHContainer container{path};
    if (container.LoadSectionExeFS(".code", code) != Loader::ResultStatus::Success) {
        code.clear();
    }
    return code;
}

/// Where the recompiler notes which generation of its code a library is.
std::string MadePath(u64 title_id) {
    return LibraryDirectory() + fmt::format("{:016X}.made", title_id);
}

/// Where the last start of a title notes that it could not use the library.
std::string RefusedPath(u64 title_id) {
    return LibraryDirectory() + fmt::format("{:016X}.refused", title_id);
}

/// Notes for the page of the game whether a start could use the library that the title has.
void NoteStart(u64 title_id, bool used) {
    {
        std::scoped_lock lock{store_mutex};
        if (!override_path.empty()) {
            return;
        }
    }
    const std::string path = RefusedPath(title_id);
    DeleteUnused(path);
    if (!used) {
        FileUtil::WriteStringToFile(true, Direct(path), "1\n");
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
    return std::strtoul(text.c_str(), nullptr, 10) < Generation;
}

bool IsLibraryRefused(u64 title_id) {
    if (!HasLibrary(title_id)) {
        return false;
    }
    const auto written = [](const std::string& path, std::error_code& error) {
        return std::filesystem::last_write_time(reinterpret_cast<const char8_t*>(path.c_str()),
                                                error);
    };
    std::error_code error;
    const auto refused = written(RefusedPath(title_id), error);
    if (error) {
        return false;
    }
    // A library that was made since then has not been tried yet
    const auto made = written(LibraryPath(title_id), error);
    return !error && made <= refused;
}

std::string LibraryPath(u64 title_id) {
    std::scoped_lock lock{store_mutex};
    return PathFor(title_id);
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
    return true;
}

bool ShouldRun(u64 title_id, Loader::AppLoader& loader) {
    if (!enabled || !HasLibrary(title_id)) {
        return false;
    }
    const auto library = OpenForTitle(title_id);
    if (!library) {
        NoteStart(title_id, false);
        return false;
    }
    std::vector<u8> code = ReadUpdateCode(title_id);
    if (code.empty() && loader.ReadCode(code) != Loader::ResultStatus::Success) {
        // The check while the game runs still finds what does not match.
        NoteStart(title_id, true);
        return true;
    }
    const u32 stale = library->CountStale(code);
    if (stale > library->FunctionCount() / 4) {
        LOG_WARNING(
            Core_ARM11,
            "{} of {} recompiled functions of {:016X} do not match the game's code. It runs "
            "without them until it is recompiled",
            stale, library->FunctionCount(), title_id);
        NoteStart(title_id, false);
        return false;
    }
    NoteStart(title_id, true);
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
