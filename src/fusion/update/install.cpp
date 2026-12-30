// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <thread>
#include <vector>
#include <cryptopp/filters.h>
#include <cryptopp/hex.h>
#include <cryptopp/sha.h>
#ifndef _WIN32
#include <sys/stat.h>
#endif
#ifdef __APPLE__
#include <cstdio>
#include <fcntl.h>
#include <sys/sysctl.h>
#include <unistd.h>
#endif
#include "common/logging/log.h"
#include "fusion/import/import_files.h"
#include "fusion/update/parts.h"
#include "fusion/update/replace.h"
#include "fusion/update/zip.h"

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace Fusion::Update {

namespace {

/// What an update leaves free, so that nobody's system gets stuck
constexpr u64 Reserve = 64ULL << 20;

fs::path LockFile(const fs::path& work) {
    return work / "lock";
}

/// What Download brings. The name is always the same, so that none from outside is used.
fs::path Package(const fs::path& work) {
    return work / "package";
}

bool HasSpace(const fs::path& folder, u64 bytes) {
    std::error_code error;
    const fs::space_info space = fs::space(folder, error);
    return error || space.available >= bytes + Reserve; // Not every drive tells
}

/// Removes what is in the work folder, except for its lock. Not while the old version could be
/// needed: see replace.h for the steps, and InstallBundle for an app that is not in its place.
bool Empty(const Place& place, const fs::path& work) {
    if (!IsGone(work / "steps") || IsGone(Import::Root(place.root))) {
        return false;
    }
    bool is_empty = true;
    std::error_code error;
    std::vector<fs::path> inside;
    for (fs::directory_iterator it(work, error), end; !error && it != end; it.increment(error)) {
        if (it->path() != LockFile(work)) {
            inside.push_back(it->path());
        }
    }
    for (const fs::path& path : inside) {
        fs::remove_all(path, error);
        is_empty = !Import::IsThere(path) && is_empty;
    }
    return is_empty;
}

/// Does something in the work folder that no other copy of this program may do at the same time
Problem Alone(const Place& place, const std::function<Problem(const fs::path& work)>& action) {
    const fs::path work = WorkFolder(place);
    std::error_code error;
    fs::create_directory(work, error);
    if (!Import::IsFolder(work)) {
        LOG_ERROR(Frontend, "Could not make {}: {}", Import::ToText(work), error.message());
        return ProblemOf(error.default_error_condition().value());
    }
    Problem problem = Problem::CannotReplace;
    {
        const Import::Lock lock(LockFile(work));
        if (!lock.IsBusy()) {
            problem = action(work);
            if (problem != Problem::None) {
                Empty(place, work);
                if (!IsGone(work / "steps") || IsGone(Import::Root(place.root))) {
                    problem = Problem::NotBack;
                }
            }
        }
    }
    fs::remove(work, error); // Only if nothing is left in it
    return problem;
}

/// Makes sure that the program is whole. Before that, nothing of an earlier update may be removed.
bool Settle(const Place& place, const fs::path& work, const MoveFunction& move) {
    const fs::path root = Import::Root(place.root);
    return !IsGone(root) && (place.kind != Kind::Folder || SettleSteps(root, work, move));
}

/// Whether it is what the list promised
bool Fits(const fs::path& path, const Release& release) {
    std::error_code error;
    return fs::file_size(path, error) == release.size && !error && Sha256(path) == release.sha256;
}

std::vector<u8> ReadStart(const fs::path& path) {
    std::vector<u8> bytes(4096);
    Import::File file(path, false);
    bytes.resize(file ? file.Read(bytes) : 0);
    bytes.resize(4096); // Zeros fit none of the programs
    return bytes;
}

bool IsWindowsProgram(const fs::path& path) {
    const std::vector<u8> bytes = ReadStart(path);
    const std::size_t at = bytes[0x3C] | bytes[0x3D] << 8;
    constexpr std::array<u8, 6> Expected{'P', 'E', 0, 0, 0x64, 0x86}; // x64
    return bytes[0] == 'M' && bytes[1] == 'Z' && at + Expected.size() <= bytes.size() &&
           std::equal(Expected.begin(), Expected.end(), bytes.begin() + at);
}

Problem InstallFolder(const Place& place, const fs::path& work, const MoveFunction& move) {
    const auto zip = Zip::Open(Package(work));
    if (!zip) {
        return Problem::BadPackage;
    }
    const std::vector<std::string> names = zip->Names();
    const auto is_missing = [&names](std::string_view name) {
        return std::ranges::find(names, name) == names.end();
    };
    if (std::ranges::any_of(names,
                            [](const std::string& name) {
                                const std::string lower = Import::Lower(name);
                                return lower.starts_with("user/") || lower == "user" ||
                                       lower.starts_with("update.tmp");
                            }) ||
        is_missing(WindowsProgram) || is_missing("recompiler/3dsrecomp.exe") ||
        is_missing("plugins/platforms/qwindows.dll")) {
        LOG_ERROR(Frontend, "The package has too much or not enough in it");
        return Problem::BadPackage;
    }
    if (!HasSpace(work, zip->Size())) {
        return Problem::NoSpace;
    }
    if (const Problem problem = zip->Unpack(work / "new"); problem != Problem::None) {
        return problem;
    }
    if (!IsWindowsProgram(work / "new" / WindowsProgram)) {
        return Problem::BadPackage;
    }
    return Replace(Import::Root(place.root), work, names, move) ? Problem::None
                                                                : Problem::CannotReplace;
}

#ifndef _WIN32
bool IsAppImage(const fs::path& path) {
    const std::vector<u8> bytes = ReadStart(path);
    constexpr std::array<u8, 6> Elf{0x7F, 'E', 'L', 'F', 2, 1}; // 64 bit
    constexpr std::array<u8, 3> Type{'A', 'I', 2};
    return std::equal(Elf.begin(), Elf.end(), bytes.begin()) &&
           std::equal(Type.begin(), Type.end(), bytes.begin() + 8) && bytes[18] == 62 &&
           bytes[19] == 0; // x86-64
}

Problem InstallFile(const Place& place, const fs::path& work, const MoveFunction& move) {
    const fs::path package = Package(work);
    if (!IsAppImage(package)) {
        return Problem::BadPackage;
    }
    struct stat old {};
    if (stat(place.root.c_str(), &old) != 0 ||
        chmod(package.c_str(), (old.st_mode & 0777) | S_IXUSR) != 0) {
        return Problem::NotWritable;
    }
    Import::SyncFolder(package); // The rights too
    // The old one stays until the new one has started. Not every drive can do this.
    std::error_code error;
    fs::create_hard_link(place.root, work / "old", error);
    // In one step, and the running program keeps its old file
    if (!move(package, place.root)) {
        return Problem::CannotReplace;
    }
    Import::SyncFolder(place.root.parent_path());
    return Problem::None;
}
#endif

#ifdef __APPLE__
bool IsMacProgram(const fs::path& path) {
    const std::vector<u8> bytes = ReadStart(path);
#ifdef __aarch64__
    constexpr u8 Processor = 0x0C;
#else
    constexpr u8 Processor = 0x07;
#endif
    constexpr std::array<u8, 8> Expected{0xCF, 0xFA, 0xED, 0xFE, Processor, 0, 0, 1};
    return std::equal(Expected.begin(), Expected.end(), bytes.begin());
}

/// Whether macOS is new enough for an app. `open` would refuse it.
bool FitsSystem(const fs::path& app) {
    constexpr std::string_view Key = "<key>LSMinimumSystemVersion</key>";
    constexpr std::string_view Start = "<string>";
    const std::string text = Import::ReadText(app / "Contents/Info.plist").value_or("");
    std::array<char, 32> system{};
    std::size_t size = system.size() - 1;
    const std::size_t key = text.find(Key);
    const std::size_t start = key == text.npos ? key : text.find(Start, key);
    if (start == text.npos ||
        sysctlbyname("kern.osproductversion", system.data(), &size, nullptr, 0) != 0) {
        return true; // It does not say
    }
    const std::size_t from = start + Start.size();
    const std::string least = text.substr(from, text.find('<', from) - from);
    LOG_INFO(Frontend, "The new version needs macOS {}, this is {}", least, system.data());
    return CompareVersions(system.data(), least) >= 0;
}

/// Puts everything on the drive
void SyncAll(const fs::path& folder) {
    std::error_code error;
    for (fs::recursive_directory_iterator it(folder, error), end; !error && it != end;
         it.increment(error)) {
        std::error_code ignored;
        if (!it->is_symlink(ignored)) {
            Import::SyncFolder(it->path());
        }
    }
    if (const int file = open(folder.c_str(), O_RDONLY | O_CLOEXEC); file >= 0) {
        fcntl(file, F_FULLFSYNC); // Also what the drive itself still holds back
        close(file);
    }
}

Problem InstallBundle(const Place& place, const fs::path& work, u64 size,
                      const MoveFunction& move) {
    if (!HasSpace(work, size * 4)) { // Unpacked it is about three times as large
        return Problem::NoSpace;
    }
    const fs::path fresh = work / "new" / "Fusion3DS.app";
    if (!Run({"/usr/bin/ditto", "-x", "-k", Package(work), work / "new"}) ||
        !IsMacProgram(fresh / "Contents/MacOS/fusion3ds") ||
        !Import::IsThere(fresh / "Contents/Resources/recompiler/3dsrecomp") ||
        !Run({"/usr/bin/codesign", "--verify", "--deep", "--strict", fresh}) ||
        !FitsSystem(fresh)) {
        return Problem::BadPackage;
    }
    SyncAll(fresh);
    if (renamex_np(fresh.c_str(), place.root.c_str(), RENAME_SWAP) == 0) {
        Import::SyncFolder(place.root.parent_path());
        return Problem::None; // The old one is in the work folder now
    }
    if (errno != ENOTSUP && errno != EINVAL) {
        LOG_ERROR(Frontend, "Could not exchange the app: {}", errno);
        return Problem::CannotReplace;
    }
    // Not every drive can do both at once. If the computer ends right between these two, or it
    // cannot go back, the old app is still in .Fusion3DS-update/old, and only a person can bring it
    // back.
    const fs::path old = work / "old";
    if (!move(place.root, old)) {
        return Problem::CannotReplace;
    }
    if (!move(fresh, place.root)) {
        if (!move(old, place.root)) {
            LOG_CRITICAL(Frontend, "The app is in {} now", Import::ToText(old));
        }
        return Problem::CannotReplace;
    }
    Import::SyncFolder(place.root.parent_path());
    return Problem::None;
}
#endif

} // Anonymous namespace

Problem ProblemOf(int error) {
#ifndef _WIN32
    if (error == EDQUOT) {
        return Problem::NoSpace;
    }
#endif
    return error == ENOSPC ? Problem::NoSpace : Problem::NotWritable;
}

bool IsGone(const fs::path& path) {
    std::error_code error;
    return fs::symlink_status(path, error).type() == fs::file_type::not_found;
}

fs::path Inside(const fs::path& folder, std::string_view name) {
    fs::path path = folder;
    for (std::size_t end; (end = name.find('/')) != name.npos; name.remove_prefix(end + 1)) {
        path /= Import::FromText(name.substr(0, end));
    }
    return path / Import::FromText(name);
}

std::string Sha256(const fs::path& path) {
    CryptoPP::SHA256 sum;
    Import::File file(path, false);
    std::vector<u8> buffer(1 << 20);
    for (std::size_t length = buffer.size(); file && length == buffer.size();) {
        length = file.Read(buffer);
        sum.Update(buffer.data(), length);
    }
    if (!file) {
        return {};
    }
    std::string text;
    CryptoPP::HexEncoder encoder(new CryptoPP::StringSink(text), false);
    std::array<CryptoPP::byte, CryptoPP::SHA256::DIGESTSIZE> digest;
    sum.Final(digest.data());
    encoder.Put(digest.data(), digest.size());
    encoder.MessageEnd();
    return text;
}

bool Move(const fs::path& from, const fs::path& to) {
    std::error_code error;
    for (int i = 0; i < 10; ++i) {
        if (i > 0) {
            std::this_thread::sleep_for(200ms);
        }
        fs::rename(from, to, error);
        if (!error) {
            return true;
        }
    }
    LOG_ERROR(Frontend, "Moving {} failed: {}", Import::ToText(from), error.message());
    return false;
}

fs::path WorkFolder(const Place& place) {
    const fs::path root = Import::Root(place.root);
    switch (place.kind) {
    case Kind::Folder:
        return root / "update.tmp";
    case Kind::File:
        return Import::WithSuffix(root, ".update");
    case Kind::Bundle:
        break;
    }
    // With its name, because two apps can be in the same folder
    return root.parent_path() / Import::FromText("." + Import::ToText(root.stem()) + "-update");
}

Problem Download(Network& network, const Release& release, const Place& place,
                 const Progress& progress) {
    if (release.url.empty() || release.size == 0) {
        return Problem::BadAnswer;
    }
    return Alone(place, [&](const fs::path& work) {
        // Before anything of an earlier try is removed
        if (!Settle(place, work, Move) || !Empty(place, work)) {
            return Problem::CannotReplace;
        }
        if (!HasSpace(work, release.size)) {
            return Problem::NoSpace;
        }
        Import::File file(Package(work), true);
        if (!file) {
            return ProblemOf(file.Error());
        }
        u64 done = 0;
        bool is_wrong = false;
        auto last = std::chrono::steady_clock::time_point{};
        const auto receive = [&](const Network::Reply& reply, std::string_view piece) {
            if (reply.length.value_or(release.size) != release.size ||
                piece.size() > release.size - done) {
                is_wrong = true;
                return false;
            }
            if (!piece.empty() && !file.Write(piece.data(), piece.size())) {
                return false;
            }
            done += piece.size();
            const auto now = std::chrono::steady_clock::now();
            if (now - last < 100ms) {
                return true;
            }
            last = now;
            return progress(done, release.size);
        };
        const Problem problem = Fetch(network, release.url, receive);
        if (file) {
            file.Sync();
        }
        if (!file.Close()) {
            LOG_ERROR(Frontend, "Writing the download failed with error {}", file.Error());
            return ProblemOf(file.Error());
        }
        if (is_wrong) {
            return Problem::WrongFile;
        }
        if (problem != Problem::None) {
            return problem;
        }
        if (done < release.size) {
            return Problem::NoAnswer; // It broke off, and the server had not said how much it is
        }
        if (!progress(done, release.size)) {
            return Problem::Stopped;
        }
        return Fits(Package(work), release) ? Problem::None : Problem::WrongFile;
    });
}

Problem Install(const Release& release, const Place& place, const MoveFunction& move) {
    return Alone(place, [&](const fs::path& work) {
        if (!Settle(place, work, move)) {
            return Problem::CannotReplace;
        }
        // It is not known what has happened to it since Download looked at it
        if (!Fits(Package(work), release)) {
            return Problem::WrongFile;
        }
        std::error_code error;
        fs::remove_all(work / "new", error);
        fs::remove_all(work / "old", error);
        Problem problem = Problem::NotOurs;
        switch (place.kind) {
        case Kind::Folder:
            problem = InstallFolder(place, work, move);
            break;
        case Kind::File:
#ifndef _WIN32
            problem = InstallFile(place, work, move);
#endif
            break;
        case Kind::Bundle:
#ifdef __APPLE__
            problem = InstallBundle(place, work, release.size, move);
#endif
            break;
        }
        if (problem == Problem::None) {
            // The old version goes with CleanUp(), when it has ended and the new one could start
            fs::remove(Package(work), error);
            if (place.kind == Kind::Folder) {
                fs::remove_all(work / "new", error);
            }
        }
        return problem;
    });
}

bool Undo(const Place& place, const MoveFunction& move) {
    bool is_back = false;
    if (place.kind == Kind::Folder) {
        Alone(place, [&](const fs::path& work) {
            is_back = UndoSteps(Import::Root(place.root), work, move);
            return Problem::None; // Whatever is in the work folder stays
        });
    }
    return is_back;
}

void CleanUp(const Place& place, const MoveFunction& move) {
    const fs::path work = WorkFolder(place);
    std::error_code error;
    if (fs::symlink_status(work, error).type() != fs::file_type::directory) {
        return;
    }
    {
        const Import::Lock lock(LockFile(work));
        if (lock.IsBusy() || !Settle(place, work, move)) {
            return; // Another copy of the program updates it right now, or the next start tries
                    // again
        }
        // The old program may still be ending, and Windows does not remove one that runs
        for (int i = 0; i < 40 && !Empty(place, work); ++i) {
            std::this_thread::sleep_for(250ms);
        }
    }
    fs::remove(work, error);
}

Problem Install(const Release& release, const Place& place) {
    return Install(release, place, Move);
}

bool Undo(const Place& place) {
    return Undo(place, Move);
}

void CleanUp(const Place& place) {
    CleanUp(place, Move);
}

} // namespace Fusion::Update
