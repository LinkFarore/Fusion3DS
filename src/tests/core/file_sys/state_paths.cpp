// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <filesystem>
#include <memory>
#include <sstream>
#include <string>
#include <catch2/catch_test_macros.hpp>
#include "common/archives.h"
#include "common/file_util.h"
#include "core/file_sys/archive_sdmc.h"

TEST_CASE("Save states know the user folder by its name only", "[core][file_sys]") {
    using FileUtil::UserPath;
    // Stays where it is when the user folder changes
    const std::string card = FileUtil::GetUserPath(UserPath::SDMCDir);
    const auto top = std::filesystem::temp_directory_path() / "fusion3ds_state_paths";
    const auto folder = [&top](const char* name) {
        std::filesystem::create_directories(top / name);
        return (top / name).generic_string() + "/";
    };
    const auto save = [](const std::string& mount_point) {
        const std::unique_ptr<FileSys::ArchiveBackend> archive =
            std::make_unique<FileSys::SDMCArchive>(mount_point, nullptr);
        std::ostringstream state;
        oarchive{state} << archive;
        return state.str();
    };
    const auto load = [](const std::string& state) {
        std::unique_ptr<FileSys::ArchiveBackend> archive;
        std::istringstream stream{state};
        iarchive{stream} >> archive;
        return archive->GetName();
    };

    // The SD card in the user folder, which then moves
    const std::string first = folder("first");
    const std::string second = folder("second");
    FileUtil::UpdateUserPath(UserPath::UserDir, first);
    std::string state = save(first + "sdmc/");
    CHECK(state.find("fusion3ds_state_paths") == std::string::npos);
    CHECK(load(state) == "SDMCArchive: " + first + "sdmc/");
    FileUtil::UpdateUserPath(UserPath::UserDir, second);
    CHECK(load(state) == "SDMCArchive: " + second + "sdmc/");

    // One in a folder of its own
    state = save(card);
    CHECK(state.find(card) == std::string::npos);
    CHECK(load(state) == "SDMCArchive: " + card);

    // One in the user folder, and then the player chooses another one
    FileUtil::UpdateUserPath(UserPath::UserDir, first);
    FileUtil::UpdateUserPath(UserPath::SDMCDir, folder("first/sdmc"));
    state = save(first + "sdmc/");
    FileUtil::UpdateUserPath(UserPath::SDMCDir, second);
    CHECK(load(state) == "SDMCArchive: " + second);

    // Any other folder stays what it is
    CHECK(load(save("/elsewhere/")) == "SDMCArchive: /elsewhere/");

    FileUtil::SetUserPath();
    std::filesystem::remove_all(top);
}
