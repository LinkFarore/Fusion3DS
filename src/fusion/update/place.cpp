// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <string>
#include <system_error>
#include <vector>
#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#include "common/logging/log.h"
#include "fusion/import/import_files.h"
#include "fusion/update/parts.h"
#include "fusion/update/replace.h"

#ifndef _WIN32
extern char** environ;
#endif

namespace fs = std::filesystem;

namespace Fusion::Update {

namespace {

/// Tries it out. Rights alone do not tell everything, such as that a drive is read-only.
[[maybe_unused]] bool CanWriteIn(const fs::path& folder) {
    const fs::path test = Import::Root(folder) / ".fusion3ds-update-test";
    std::error_code error;
    fs::create_directory(test, error);
    std::error_code ignored;
    fs::remove(test, ignored);
    return !error;
}

[[maybe_unused]] bool IsFile(const fs::path& path) {
    std::error_code error;
    return fs::is_regular_file(path, error);
}

#ifndef _WIN32
/// The files that are open now stay with this program.
void KeepFiles() {
#ifdef __APPLE__
    const char* const folder = "/dev/fd";
#else
    const char* const folder = "/proc/self/fd";
#endif
    std::error_code error;
    for (fs::directory_iterator it(folder, error), end; !error && it != end; it.increment(error)) {
        const int file = std::atoi(it->path().filename().c_str());
        const int flags = fcntl(file, F_GETFD);
        if (file > STDERR_FILENO && flags >= 0) {
            fcntl(file, F_SETFD, flags | FD_CLOEXEC);
        }
    }
}

/// What the player had before the AppImage and its AppRun (tools/packaging/package-linux.py) added
/// their own, and before this program changed anything
std::vector<std::string> PlayersEnvironment() {
    std::vector<std::string> variables;
#ifdef __linux__
    std::string text;
    if (Import::File file("/proc/self/environ", false); file) {
        std::vector<u8> buffer(1 << 16);
        for (std::size_t length = buffer.size(); length == buffer.size();) {
            length = file.Read(buffer);
            text.append(buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(length));
        }
    }
    for (std::size_t end; (end = text.find('\0')) != text.npos; text.erase(0, end + 1)) {
        variables.push_back(text.substr(0, end));
    }
#endif
    if (variables.empty()) {
        for (char** variable = environ; variable && *variable; ++variable) {
            variables.emplace_back(*variable);
        }
    }
    // Without FUSE an AppImage can only run unpacked, which the player may have asked for in words.
    const bool is_unpacked = std::ranges::any_of(variables, [](const std::string& variable) {
        return variable.starts_with("APPDIR=") &&
               variable.find("/appimage_extracted_") != variable.npos;
    });
    std::erase_if(variables, [](const std::string& variable) {
        return variable.starts_with("APPDIR=") || variable.starts_with("APPIMAGE=") ||
               variable.starts_with("ARGV0=") || variable.starts_with("OWD=") ||
               variable.starts_with("APPIMAGE_EXTRACT_AND_RUN=") ||
               variable == "QT_QPA_PLATFORM=xcb;wayland";
    });
    if (is_unpacked) {
        variables.push_back("APPIMAGE_EXTRACT_AND_RUN=1");
    }
    return variables;
}

/// Returns 0 if it could not be started
pid_t Spawn(const std::vector<std::string>& command, const std::vector<std::string>& environment,
            bool is_own_session) {
    const auto pointers = [](const std::vector<std::string>& texts) {
        std::vector<char*> result;
        for (const std::string& text : texts) {
            result.push_back(const_cast<char*>(text.c_str()));
        }
        result.push_back(nullptr);
        return result;
    };
    posix_spawnattr_t attributes;
    posix_spawnattr_init(&attributes);
    sigset_t pipe; // Https has turned this one off, and that would stay so in the new program
    sigemptyset(&pipe);
    sigaddset(&pipe, SIGPIPE);
    posix_spawnattr_setsigdefault(&attributes, &pipe);
    short flags = POSIX_SPAWN_SETSIGDEF;
#ifdef POSIX_SPAWN_SETSID
    if (is_own_session) {
        flags |= POSIX_SPAWN_SETSID; // It does not end with the terminal of this one
    }
#endif
    posix_spawnattr_setflags(&attributes, flags);
    pid_t id = 0;
    const int error = posix_spawn(&id, command.front().c_str(), nullptr, &attributes,
                                  pointers(command).data(), pointers(environment).data());
    posix_spawnattr_destroy(&attributes);
    if (error != 0) {
        LOG_ERROR(Frontend, "Could not start {}: error {}", command.front(), error);
        return 0;
    }
    return id;
}
#endif

} // Anonymous namespace

System ThisSystem() {
#ifdef _WIN32
    return System::Windows;
#elif defined(__APPLE__) && defined(__aarch64__)
    return System::MacApple;
#elif defined(__APPLE__)
    return System::MacIntel;
#else
    return System::Linux;
#endif
}

#if defined(_WIN32) && defined(_M_X64)
std::variant<Place, Problem> FindPlace() {
    std::wstring name(32768, L'\0');
    const DWORD length = GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size()));
    name.resize(length < name.size() ? length : 0);
    const fs::path program{name};
    const fs::path root = program.parent_path();
    const fs::path files = Import::Root(root);
    // A folder that was built by hand has no licences.
    if (Import::Lower(Import::ToText(program.filename())) != WindowsProgram ||
        !IsFile(files / "recompiler" / "3dsrecomp.exe") || !Import::IsFolder(files / "licences") ||
        !IsFile(files / "plugins" / "platforms" / "qwindows.dll")) {
        return Problem::NotOurs;
    }
    if (!CanWriteIn(root)) {
        return Problem::NotWritable;
    }
    return Place{Kind::Folder, root, program};
}
#elif defined(__APPLE__)
std::variant<Place, Problem> FindPlace() {
    u32 size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string name(size, '\0');
    std::error_code error;
    if (_NSGetExecutablePath(name.data(), &size) != 0) {
        return Problem::NotOurs;
    }
    const fs::path program = fs::canonical(name.c_str(), error);
    const fs::path contents = program.parent_path().parent_path();
    const fs::path root = contents.parent_path();
    // An app that was built by hand has no licences.
    if (error || program.parent_path().filename() != "MacOS" || contents.filename() != "Contents" ||
        root.extension() != ".app" ||
        !IsFile(contents / "Resources" / "recompiler" / "3dsrecomp") ||
        !Import::IsFolder(contents / "Resources" / "licences")) {
        return Problem::NotOurs;
    }
    if (root.native().find("/AppTranslocation/") != std::string::npos) {
        return Problem::Moved;
    }
    if (!CanWriteIn(root.parent_path()) || access(root.c_str(), W_OK) != 0) {
        return Problem::NotWritable;
    }
    return Place{Kind::Bundle, root, program};
}
#elif defined(__linux__) && defined(__x86_64__) && !defined(__ANDROID__)
std::variant<Place, Problem> FindPlace() {
    const char* const image = std::getenv("APPIMAGE");
    const char* const mount = std::getenv("APPDIR");
    if (!image || !mount || !*mount) {
        return Problem::NotOurs;
    }
    // Both variables can also come from another AppImage that has started this program.
    std::error_code error;
    const fs::path program = fs::canonical("/proc/self/exe", error);
    if (error || program != fs::canonical(mount, error) / "usr/bin/fusion3ds" || error) {
        return Problem::NotOurs;
    }
    const fs::path folder = program.parent_path().parent_path();
    const fs::path root = fs::canonical(image, error);
    if (error || !IsFile(root) || !IsFile(folder / "bin/recompiler/3dsrecomp") ||
        !Import::IsFolder(folder / "share/doc/fusion3ds/licences")) {
        return Problem::NotOurs;
    }
    if (!CanWriteIn(root.parent_path())) {
        return Problem::NotWritable;
    }
    return Place{Kind::File, root, root};
}
#else
std::variant<Place, Problem> FindPlace() {
    return Problem::NotOurs;
}
#endif

#ifdef _WIN32
bool Start(const Place& place) {
    std::wstring command = L'"' + place.program.wstring() + L'"';
    STARTUPINFOW start{};
    start.cb = sizeof(start);
    PROCESS_INFORMATION process{};
    // It inherits no open files.
    if (!CreateProcessW(place.program.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr,
                        place.program.parent_path().c_str(), &start, &process)) {
        LOG_ERROR(Frontend, "Could not start {}: error {}", Import::ToText(place.program),
                  GetLastError());
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}
#else
bool Start(const Place& place) {
    KeepFiles();
    std::vector<std::string> command{place.program.native()};
    if (place.kind == Kind::Bundle) {
        command = {"/usr/bin/open", "-n", place.root.native()};
    }
    return Spawn(command, PlayersEnvironment(), true) != 0;
}

bool Run(const std::vector<fs::path>& command) {
    std::vector<std::string> words;
    for (const fs::path& word : command) {
        words.push_back(word.native());
    }
    const pid_t id = Spawn(words, PlayersEnvironment(), false);
    int status = -1;
    while (id != 0 && waitpid(id, &status, 0) < 0 && errno == EINTR) {
    }
    if (id == 0 || !WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        LOG_ERROR(Frontend, "{} ended with status {}", words.front(), status);
        return false;
    }
    return true;
}
#endif

} // namespace Fusion::Update
