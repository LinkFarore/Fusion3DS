// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <chrono>
#include <filesystem>
#include <string>
#include <utility>
#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/scope_exit.h"
#include "core/core.h"
#include "core/loader/3dsx.h"
#include "fusion/cpu/recomp_abi.h"
#include "fusion/cpu/recomp_store.h"

using namespace Fusion::Recomp;

namespace {

constexpr u64 Title = 0x0004000000ABCD00;

std::string MakeFolder(const char* name) {
    std::string folder = (std::filesystem::temp_directory_path() / name).generic_string() + '/';
    REQUIRE(FileUtil::CreateFullPath(folder));
    SetLibraryDirectory(folder);
    return folder;
}

} // namespace

TEST_CASE("Recompiled code of an older version is recognized", "[fusion][cpu]") {
    const std::string folder = MakeFolder("fusion3ds-recomp-store");
    SCOPE_EXIT({
        SetLibraryDirectory({});
        FileUtil::DeleteDirRecursively(folder);
    });
    const std::string made = folder + "0004000000ABCD00.made";
    const auto write = [](const std::string& path, const std::string& text) {
        FileUtil::WriteStringToFile(true, path, text);
    };

    // Without a library there is nothing to make again
    write(made, "1\n");
    REQUIRE_FALSE(IsLibraryOld(Title));

    write(LibraryPath(Title), "not a real library, nothing here opens it");
    REQUIRE(HasLibrary(Title));
    REQUIRE(IsLibraryOld(Title));
    for (const auto& [text, old] :
         {std::pair{fmt::format("{}\n", Generation), false},
          std::pair{fmt::format("{}\n", Generation + 1), false},
          std::pair{fmt::format("{}\n", Generation - 1), true}, std::pair{std::string{}, true},
          std::pair{std::string{"?"}, true}}) {
        CAPTURE(text);
        write(made, text);
        REQUIRE(IsLibraryOld(Title) == old);
    }

    // 0.2.0 made the library again and knows nothing of the file
    write(made, fmt::format("{}\n", Generation));
    std::filesystem::last_write_time(LibraryPath(Title), std::filesystem::last_write_time(made) +
                                                             std::chrono::seconds{2});
    REQUIRE(IsLibraryOld(Title));

    // Versions before 0.3 left no such file
    REQUIRE(FileUtil::Delete(made));
    REQUIRE(IsLibraryOld(Title));

    write(made, "1\n");
    REQUIRE(DeleteLibrary(Title));
    REQUIRE_FALSE(HasLibrary(Title));
    REQUIRE_FALSE(FileUtil::Exists(made));
}

TEST_CASE("The page of a game knows that its recompiled code was not used", "[fusion][cpu]") {
    const std::string folder = MakeFolder("fusion3ds-recomp-refused");
    SCOPE_EXIT({
        SetLibraryDirectory({});
        FileUtil::DeleteDirRecursively(folder);
    });
    FileUtil::IOFile no_game;
    Loader::AppLoader_THREEDSX loader{Core::System::GetInstance(), std::move(no_game), {}, {}};
    const std::string refused = folder + "0004000000ABCD00.refused";

    // Without a library there is nothing that could be refused
    REQUIRE_FALSE(ShouldRun(Title, loader));
    REQUIRE(WhyRefused(Title) == Refusal::None);
    REQUIRE_FALSE(FileUtil::Exists(refused));

    // Nobody has tried this one yet
    FileUtil::WriteStringToFile(true, LibraryPath(Title), "not a real library");
    REQUIRE(WhyRefused(Title) == Refusal::None);

    // Turned off is not refused
    SetEnabled(false);
    REQUIRE_FALSE(ShouldRun(Title, loader));
    SetEnabled(true);
    REQUIRE(WhyRefused(Title) == Refusal::None);

    REQUIRE_FALSE(ShouldRun(Title, loader));
    REQUIRE(WhyRefused(Title) == Refusal::DoesNotFit);
    REQUIRE_FALSE(ShouldRun(Title, loader));
    REQUIRE(WhyRefused(Title) == Refusal::DoesNotFit);

    // Recompiled again since then
    std::filesystem::last_write_time(LibraryPath(Title), std::filesystem::last_write_time(refused) +
                                                             std::chrono::seconds{2});
    REQUIRE(WhyRefused(Title) == Refusal::None);

    REQUIRE(DeleteLibrary(Title));
    REQUIRE_FALSE(FileUtil::Exists(refused));
}

TEST_CASE("New games are recompiled by themselves until the player decides", "[fusion][cpu]") {
    const std::string folder = MakeFolder("fusion3ds-recomp-itself");
    SCOPE_EXIT({
        SetLibraryDirectory({});
        FileUtil::DeleteDirRecursively(folder);
    });
    const std::string refused = folder + "0004000000ABCD00.refused";
    const std::string by_hand = folder + "0004000000ABCD00.byhand";
    const auto make_library = [](const std::string& after) {
        FileUtil::WriteStringToFile(true, LibraryPath(Title), "not a real library");
        std::filesystem::last_write_time(
            LibraryPath(Title), std::filesystem::last_write_time(after) + std::chrono::seconds{2});
    };

    REQUIRE(CanBeMadeByItself(Title));
    REQUIRE_FALSE(CanBeMadeByItself(0));                  // Homebrew without an ID
    REQUIRE_FALSE(CanBeMadeByItself(0x0004001000022000)); // A program of the console itself

    // It did not work, or the player stopped it
    LeaveToPlayer(Title);
    REQUIRE_FALSE(CanBeMadeByItself(Title));

    // Then the player made it, and an update came
    make_library(by_hand);
    REQUIRE_FALSE(CanBeMadeByItself(Title));
    FileUtil::WriteStringToFile(true, refused, "1\n");
    std::filesystem::last_write_time(refused, std::filesystem::last_write_time(LibraryPath(Title)) +
                                                  std::chrono::seconds{2});
    REQUIRE(WhyRefused(Title) == Refusal::DoesNotFit);
    REQUIRE(CanBeMadeByItself(Title));

    // To make it again does not help against a mod
    const auto when = std::filesystem::last_write_time(refused);
    FileUtil::WriteStringToFile(true, refused, "2\n");
    std::filesystem::last_write_time(refused, when);
    REQUIRE(WhyRefused(Title) == Refusal::Mod);
    REQUIRE_FALSE(CanBeMadeByItself(Title));

    // Whoever deletes it does not want it back the next time
    REQUIRE(DeleteLibrary(Title));
    REQUIRE_FALSE(CanBeMadeByItself(Title));
    make_library(by_hand);
    REQUIRE(FileUtil::Delete(LibraryPath(Title)));
    REQUIRE_FALSE(CanBeMadeByItself(Title));
}

#ifndef _WIN32
TEST_CASE("Hints reach a file that an older version made read-only", "[fusion][cpu]") {
    const std::string folder = MakeFolder("fusion3ds-recomp-hints");
    SCOPE_EXIT({
        SetLibraryDirectory({});
        FileUtil::DeleteDirRecursively(folder);
    });
    const std::string path = folder + "0004000000ABCD00.hints";
    SaveHints(Title, {{0x00100000, 1}});
    std::filesystem::permissions(path, std::filesystem::perms::owner_read);
    SaveHints(Title, {{0x00200001, 1}});
    std::string text;
    REQUIRE(FileUtil::ReadFileToString(true, path, text) > 0);
    REQUIRE(text == "00100000\n00200001\n");
}
#endif
