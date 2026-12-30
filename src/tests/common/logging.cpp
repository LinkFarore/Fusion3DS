// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <filesystem>
#include <string>
#include <catch2/catch_test_macros.hpp>

#include "common/file_util.h"
#include "common/logging/backend.h"

TEST_CASE("The log of the last game stays until there is another one", "[common]") {
    const auto folder = std::filesystem::temp_directory_path() / "fusion3ds-log-test";
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    const std::string log = (folder / "log.txt").string();
    const std::string old_log = (folder / "log.old.txt").string();
    const auto write = [&log](const std::string& text) {
        FileUtil::WriteStringToFile(true, log, text);
    };
    const auto read = [](const std::string& path) {
        std::string text;
        FileUtil::ReadFileToString(true, path, text);
        return text;
    };
    const std::string game = "Frontend <Info> BootGame: Fusion3DS starting...\n";

    // Nothing there yet
    Common::Log::KeepLastLog(log);
    CHECK_FALSE(FileUtil::Exists(old_log));

    write("no game 1");
    Common::Log::KeepLastLog(log);
    CHECK(read(old_log) == "no game 1");
    CHECK_FALSE(FileUtil::Exists(log));

    write(game + "1");
    Common::Log::KeepLastLog(log);
    CHECK(read(old_log) == game + "1");

    // The player opens the program twice, to send it
    for (int i = 0; i < 2; ++i) {
        write("no game 2");
        Common::Log::KeepLastLog(log);
        CHECK(read(old_log) == game + "1");
    }

    write(game + "2");
    Common::Log::KeepLastLog(log);
    CHECK(read(old_log) == game + "2");

    // A long one is not read, and counts as one with a game
    const std::string large((1 << 20) + 1, 'x');
    write(large);
    Common::Log::KeepLastLog(log);
    CHECK(read(old_log) == large);

    std::filesystem::remove_all(folder);
}
