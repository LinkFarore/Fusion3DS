// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include "common/common_paths.h"
#include "common/file_util.h"
#include "common/logging/log.h"
#include "common/zstd_compression.h"
#include "core/file_sys/archive_ncch.h"
#include "core/file_sys/file_backend.h"
#include "core/file_sys/ncch_container.h"
#include "core/file_sys/romfs_reader.h"
#include "core/hle/service/am/am.h"
#include "core/hle/service/fs/archive.h"
#include "fusion/mii/parts.h"
#include "fusion/mii/parts_data.h"
#if defined(ANDROID) && !defined(HAVE_LIBRETRO_VFS)
#include "common/android_utils.h"
#endif

namespace Fusion::Miis {

namespace {

constexpr u64 PartsTitle = 0x0004009B00010202;
constexpr u64 MaxFileSize = 64 * 1024 * 1024;

std::string PlayersFile() {
    return FileUtil::GetUserPath(FileUtil::UserPath::SysDataDir) + "CFL_Res.dat";
}

std::shared_ptr<const Parts> Share(std::optional<Parts> parts) {
    return parts ? std::make_shared<const Parts>(std::move(*parts)) : nullptr;
}

std::optional<Parts> ReadFile(const std::string& path) {
    FileUtil::IOFile file{path, "rb"};
    if (!file.IsOpen() || file.GetSize() > MaxFileSize) {
        return std::nullopt;
    }
    std::vector<u8> bytes(static_cast<std::size_t>(file.GetSize()));
    if (file.ReadBytes(bytes.data(), bytes.size()) != bytes.size()) {
        return std::nullopt;
    }
    return Parts::Read(std::move(bytes));
}

/// From CFL_Res.dat itself, or from a system title with it.
std::optional<Parts> ReadAnyFile(const std::string& path) {
    if (auto parts = ReadFile(path)) {
        return parts;
    }
    FileSys::NCCHContainer title{path};
    std::shared_ptr<FileSys::RomFSReader> reader;
    if (title.ReadRomFS(reader) != Loader::ResultStatus::Success || !reader ||
        reader->GetSize() > MaxFileSize) {
        return std::nullopt;
    }
    std::vector<u8> romfs(reader->GetSize());
    if (reader->ReadFile(0, romfs.size(), romfs.data()) != romfs.size()) {
        return std::nullopt;
    }
    return Parts::ReadRomFS(romfs);
}

/// Whether games get the parts of the system title. It can be there and not be readable, for
/// example after the data of the console that it belongs to was removed.
bool IsTitleInUse() {
    const auto file = Service::AM::GetTitleContent(Service::FS::MediaType::NAND, PartsTitle, 0);
    if (!file || !file->IsOpen()) {
        return false;
    }
    FileSys::NCCHContainer title{file.get()};
    std::shared_ptr<FileSys::RomFSReader> reader;
    return title.ReadRomFS(reader) == Loader::ResultStatus::Success && reader;
}

/// Moves a file to a place where there may be one already. If it fails, that one is still there.
bool Replace(const std::string& from, const std::string& to) {
#if defined(ANDROID) && !defined(HAVE_LIBRETRO_VFS)
    if (!AndroidUtils::CanUseRawFS() && FileUtil::Exists(to)) {
        // Renaming does not replace a file here.
        const std::string old = to + ".old";
        if (FileUtil::Exists(old)) {
            FileUtil::Delete(old);
        }
        if (!FileUtil::Rename(to, old)) {
            return false;
        }
        if (!FileUtil::Rename(from, to)) {
            FileUtil::Rename(old, to);
            return false;
        }
        FileUtil::Delete(old);
        return true;
    }
#endif
    return FileUtil::Rename(from, to);
}

/// Empty if the title is not installed.
std::vector<u8> InstalledRomFS() {
    FileSys::NCCHArchive archive{PartsTitle, Service::FS::MediaType::NAND};
    const FileSys::Path path{std::vector<u8>(20, 0)}; // The RomFS
    FileSys::Mode mode{};
    mode.read_flag.Assign(1);
    const auto file = archive.OpenFile(path, mode, 0);
    if (file.Failed()) {
        return {};
    }
    std::vector<u8> romfs(std::min<u64>((*file)->GetSize(), MaxFileSize));
    const auto size = (*file)->Read(0, romfs.size(), romfs.data());
    romfs.resize(size.Succeeded() ? std::min(*size, romfs.size()) : 0);
    return romfs;
}

} // namespace

std::shared_ptr<const Parts> OwnParts() {
    return Share(Parts::Read(Common::Compression::DecompressDataZSTD(PartsData)));
}

std::shared_ptr<const Parts> PlayersOrOwnParts() {
    if (const std::string path = PlayersFile(); FileUtil::Exists(path)) {
        if (auto parts = Share(ReadFile(path))) {
            return parts;
        }
        LOG_ERROR(Frontend, "{} is not a complete file with Mii parts. Using our own", path);
    }
    return OwnParts();
}

std::shared_ptr<const Parts> PartsInUse() {
    // Without the title, the archive answers with PlayersOrOwnParts().
    if (auto parts = Share(Parts::ReadRomFS(InstalledRomFS()))) {
        return parts;
    }
    LOG_ERROR(Frontend, "The installed Mii parts cannot be read. Using others");
    return PlayersOrOwnParts();
}

Source SourceInUse() {
    if (IsTitleInUse()) {
        return Source::Console;
    }
    return ReadFile(PlayersFile()) ? Source::PlayersFile : Source::Own;
}

Import ImportParts(const std::string& path) {
    const auto parts = ReadAnyFile(path);
    if (!parts) {
        LOG_ERROR(Frontend, "{} is not a complete file with Mii parts", path);
        return Import::WrongFile;
    }
    const std::string target = PlayersFile();
    // First a file beside it, so that a full disk does not cost the one that was there before.
    const std::string copy = target + ".new";
    const bool is_written = FileUtil::CreateFullPath(target) && [&] {
        FileUtil::IOFile file{copy, "wb"};
        const auto bytes = parts->File();
        return file.WriteBytes(bytes.data(), bytes.size()) == bytes.size() && file.Flush();
    }();
    if (!is_written || !Replace(copy, target)) {
        LOG_ERROR(Frontend, "Could not write {}", target);
        FileUtil::Delete(copy);
        return Import::NotSaved;
    }
    return Import::Done;
}

bool SetPlayersPartsAside() {
    const std::string file = PlayersFile();
    if (!FileUtil::Exists(file)) {
        return true;
    }
    return Replace(file, file + ".unused");
}

} // namespace Fusion::Miis
