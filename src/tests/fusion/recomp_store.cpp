// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <filesystem>
#include <string>
#include <utility>
#include <catch2/catch_test_macros.hpp>
#include <fmt/format.h>
#include "common/file_util.h"
#include "common/scope_exit.h"
#include "fusion/cpu/recomp_abi.h"
#include "fusion/cpu/recomp_store.h"

using namespace Fusion::Recomp;

TEST_CASE("Recompiled code of an older version is recognized", "[fusion][cpu]") {
    constexpr u64 Title = 0x0004000000ABCD00;
    const std::string folder =
        (std::filesystem::temp_directory_path() / "fusion3ds-recomp-store").generic_string() + '/';
    REQUIRE(FileUtil::CreateFullPath(folder));
    SetLibraryDirectory(folder);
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

    // Versions before 0.3 left no such file
    REQUIRE(FileUtil::Delete(made));
    REQUIRE(IsLibraryOld(Title));

    write(made, "1\n");
    REQUIRE(DeleteLibrary(Title));
    REQUIRE_FALSE(HasLibrary(Title));
    REQUIRE_FALSE(FileUtil::Exists(made));
}
