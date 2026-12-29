// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <string>
#include <vector>
#ifdef _WIN32
#include <windows.h>
// After windows.h
#include <tlhelp32.h>
#include "common/string_util.h"
#elif defined(__APPLE__)
#include <libproc.h>
#elif defined(__linux__)
#include <filesystem>
#include <fstream>
#include <system_error>
#endif
#include "fusion/import/running.h"

namespace Fusion::Import {

namespace {

/// The names of all programs that run, as far as the system tells them
std::vector<std::string> ProgramNames() {
    std::vector<std::string> names;
#ifdef _WIN32
    const HANDLE list = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (list == INVALID_HANDLE_VALUE) {
        return names;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(list, &entry); more; more = Process32NextW(list, &entry)) {
        names.push_back(Common::UTF16ToUTF8(entry.szExeFile));
    }
    CloseHandle(list);
#elif defined(__APPLE__)
    std::vector<pid_t> ids(static_cast<std::size_t>(std::max(proc_listallpids(nullptr, 0), 0)) +
                           64);
    const int count = proc_listallpids(ids.data(), static_cast<int>(ids.size() * sizeof(pid_t)));
    for (int i = 0; i < count && i < static_cast<int>(ids.size()); ++i) {
        std::array<char, 2 * MAXCOMLEN + 1> name{};
        if (proc_name(ids[static_cast<std::size_t>(i)], name.data(), name.size()) > 0) {
            names.emplace_back(name.data());
        }
    }
#elif defined(__linux__)
    std::error_code error;
    for (std::filesystem::directory_iterator it("/proc", error), end; !error && it != end;
         it.increment(error)) {
        const std::string id = it->path().filename().string();
        if (id.find_first_not_of("0123456789") != std::string::npos) {
            continue;
        }
        std::string name; // Only its first 15 letters
        if (std::ifstream file(it->path() / "comm"); std::getline(file, name)) {
            names.push_back(std::move(name));
        }
    }
#endif
    for (std::string& name : names) {
        for (char& letter : name) {
            if (letter >= 'A' && letter <= 'Z') {
                letter = static_cast<char>(letter - 'A' + 'a');
            }
        }
        if (name.ends_with(".exe")) {
            name.resize(name.size() - 4);
        }
    }
    return names;
}

} // Anonymous namespace

bool IsRunning(std::string_view name) {
    struct Program {
        std::string_view name;
        std::array<std::string_view, 3> files;
    };
    static constexpr std::array programs{
        Program{"Azahar", {"azahar", "azahar-qt", "azahar.appimage"}},
        Program{"Citra", {"citra-qt", "citra", "citra-qt.appima"}},
        Program{"Lime3DS", {"lime3ds", "lime3ds-gui", "lime3ds-qt"}},
    };
    const auto program = std::ranges::find(programs, name, &Program::name);
    if (program == programs.end()) {
        return false;
    }
    return std::ranges::any_of(ProgramNames(), [&program](const std::string& running) {
        return std::ranges::find(program->files, running) != program->files.end();
    });
}

} // namespace Fusion::Import
