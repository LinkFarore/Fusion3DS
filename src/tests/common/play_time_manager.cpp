// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <filesystem>
#include <random>
#include <string>
#include <utility>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>

#include "common/common_types.h"
#include "common/file_util.h"
#include "common/play_time_manager.h"

namespace {

using Times = std::vector<std::pair<u64, u64>>;

/// Its own folder for the file with the play times.
class Folder {
public:
    Folder() {
        std::filesystem::create_directories(path);
        FileUtil::UpdateUserPath(FileUtil::UserPath::SysDataDir, path.string());
    }

    ~Folder() {
        FileUtil::UpdateUserPath(FileUtil::UserPath::SysDataDir, old_path);
        std::filesystem::remove_all(path);
    }

    void Write(const Times& times) const {
        FileUtil::IOFile file(Name(), "wb");
        for (const auto& [game, seconds] : times) {
            file.WriteObject(game);
            file.WriteObject(seconds);
        }
    }

    Times Read() const {
        FileUtil::IOFile file(Name(), "rb");
        Times times(file.GetSize() / 16);
        for (auto& [game, seconds] : times) {
            file.ReadBytes(&game, sizeof(game));
            file.ReadBytes(&seconds, sizeof(seconds));
        }
        return times;
    }

    std::string Name() const {
        return (path / "play_time.bin").string();
    }

private:
    std::string old_path = FileUtil::GetUserPath(FileUtil::UserPath::SysDataDir);
    std::filesystem::path path = std::filesystem::temp_directory_path() /
                                 fmt::format("fusion3ds_times_{}", std::random_device{}());
};

} // Anonymous namespace

TEST_CASE("Play times are saved", "[common]") {
    const Folder folder;
    folder.Write({{0x30800, 100}, {0x33400, 7}});
    {
        PlayTime::PlayTimeManager manager;
        CHECK(manager.GetPlayTime(0x30800) == 100);
        manager.ResetProgramPlayTime(0x33400);
        CHECK(folder.Read() == Times{{0x30800, 100}});
    }
    CHECK(folder.Read() == Times{{0x30800, 100}});
    CHECK_FALSE(FileUtil::Exists(folder.Name() + ".new"));
}

TEST_CASE("Play times stay if the new file cannot be written", "[common]") {
    const Folder folder;
    folder.Write({{0x30800, 100}, {0x33400, 7}});
    std::filesystem::create_directories(folder.Name() + ".new/in the way");
    {
        PlayTime::PlayTimeManager manager;
        manager.ResetProgramPlayTime(0x33400);
    }
    CHECK(folder.Read() == Times{{0x30800, 100}, {0x33400, 7}});
}
