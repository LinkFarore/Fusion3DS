// Copyright 2025 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <filesystem>
#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif
#include "common/alignment.h"
#ifdef ANDROID
#include "common/android_utils.h"
#endif
#include "common/common_paths.h"
#include "common/file_util.h"
#include "common/logging/log.h"
#include "common/play_time_manager.h"
#include "common/settings.h"
#include "common/thread.h"

namespace PlayTime {

namespace {

struct PlayTimeElement {
    ProgramId program_id;
    PlayTime play_time;
};

#define PLAY_TIME_FILENAME "play_time.bin"

std::string GetCurrentUserPlayTimePath() {
    return FileUtil::GetUserPath(FileUtil::UserPath::SysDataDir) + DIR_SEP + PLAY_TIME_FILENAME;
}

[[nodiscard]] bool ReadPlayTimeFile(PlayTimeDatabase& out_play_time_db) {
    const auto filepath = GetCurrentUserPlayTimePath();
    const auto old_filepath =
        FileUtil::GetUserPath(FileUtil::UserPath::LogDir) + DIR_SEP + PLAY_TIME_FILENAME;

    if (FileUtil::Exists(old_filepath) && !FileUtil::Exists(filepath)) {
        static_cast<void>(FileUtil::Rename(old_filepath, filepath));
    }

    out_play_time_db.clear();

    if (FileUtil::Exists(filepath)) {
        FileUtil::IOFile file{filepath, "rb"};
        if (!file.IsOpen()) {
            LOG_ERROR(Frontend, "Failed to open play time file: {}", filepath);
            return false;
        }

        const size_t num_elements = file.GetSize() / sizeof(PlayTimeElement);
        std::vector<PlayTimeElement> elements(num_elements);

        if (file.ReadSpan<PlayTimeElement>(elements) != num_elements) {
            return false;
        }

        for (const auto& [program_id, play_time] : elements) {
            if (program_id != 0) {
                out_play_time_db[program_id] = play_time;
            }
        }
    }

    return true;
}

[[nodiscard]] bool WritePlayTimeFile(const PlayTimeDatabase& play_time_db) {
    const auto filepath = GetCurrentUserPlayTimePath();

    // Fusion3DS: this happens every 30 seconds. If the program ends in between, the times until
    // then must still be there, so a complete new file takes the place of the old one.
#ifdef ANDROID
    const bool replace = AndroidUtils::CanUseRawFS();
#else
    constexpr bool replace = true;
#endif
    const auto written_path = replace ? filepath + ".new" : filepath;

    FileUtil::IOFile file{written_path, "wb"};
    if (!file.IsOpen()) {
        LOG_ERROR(Frontend, "Failed to open play time file: {}", written_path);
        return false;
    }

    std::vector<PlayTimeElement> elements;
    elements.reserve(play_time_db.size());

    for (auto& [program_id, play_time] : play_time_db) {
        if (program_id != 0) {
            elements.push_back(PlayTimeElement{program_id, play_time});
        }
    }

    bool written = file.WriteSpan<PlayTimeElement>(elements) == elements.size() && file.Flush();
    if (!replace) {
        return written;
    }
#ifdef _WIN32
    written = written && _commit(file.GetFd()) == 0;
#else
    written = written && fsync(file.GetFd()) == 0;
#endif
    written = file.Close() && written;
    if (written && FileUtil::Rename(written_path, filepath)) {
        return true;
    }
    FileUtil::Delete(written_path);
    return false;
}

} // namespace

PlayTimeManager::PlayTimeManager() {
    if (!ReadPlayTimeFile(database)) {
        LOG_ERROR(Frontend, "Failed to read play time database! Resetting to default.");
    }
}

PlayTimeManager::~PlayTimeManager() {
    Save();
}

void PlayTimeManager::SetProgramId(u64 program_id) {
    running_program_id = program_id;
}

void PlayTimeManager::Start() {
    play_time_thread = std::jthread([&](std::stop_token stop_token) { AutoTimestamp(stop_token); });
}

void PlayTimeManager::Stop() {
    play_time_thread = {};
}

void PlayTimeManager::AutoTimestamp(std::stop_token stop_token) {
    Common::SetCurrentThreadName("PlayTimeReport");

    using namespace std::literals::chrono_literals;
    using std::chrono::seconds;
    using std::chrono::steady_clock;

    auto timestamp = steady_clock::now();

    const auto GetDuration = [&]() -> u64 {
        const auto last_timestamp = std::exchange(timestamp, steady_clock::now());
        const auto duration = std::chrono::duration_cast<seconds>(timestamp - last_timestamp);
        return static_cast<u64>(duration.count());
    };

    while (!stop_token.stop_requested()) {
        Common::StoppableTimedWait(stop_token, 30s);

        {
            std::scoped_lock lock{mutex};
            database[running_program_id] += GetDuration();
        }
        Save();
    }
}

void PlayTimeManager::Save() {
    std::scoped_lock lock{mutex};
    if (!WritePlayTimeFile(database)) {
        LOG_ERROR(Frontend, "Failed to update play time database!");
    }
}

void PlayTimeManager::Reload() {
    std::scoped_lock lock{mutex};
    if (!ReadPlayTimeFile(database)) {
        LOG_ERROR(Frontend, "Failed to read play time database!");
    }
}

u64 PlayTimeManager::GetPlayTime(u64 program_id) const {
    std::scoped_lock lock{mutex};
    auto it = database.find(program_id);
    if (it != database.end()) {
        return it->second;
    } else {
        return 0;
    }
}

void PlayTimeManager::ResetProgramPlayTime(u64 program_id) {
    {
        std::scoped_lock lock{mutex};
        database.erase(program_id);
    }
    Save();
}

} // namespace PlayTime
