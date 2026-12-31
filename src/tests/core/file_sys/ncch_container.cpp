// Copyright 2026 Fusion3DS Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <cstring>
#include <filesystem>
#include <string_view>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "common/common_types.h"
#include "common/file_util.h"
#include "core/file_sys/ncch_container.h"

using Loader::ResultStatus;

namespace {

void Put(std::vector<u8>& file, std::size_t at, u32 number) {
    std::memcpy(file.data() + at, &number, sizeof(number));
}

/// The code of a game that has nothing but this packed code
ResultStatus LoadCode(const std::vector<u8>& packed, std::vector<u8>& code) {
    constexpr std::size_t EXEFS = 0xA00;
    std::vector<u8> file(EXEFS + 0x200);
    std::memcpy(file.data() + 0x100, "NCCH", 4);
    file[0x18F] = 0x04; // Not encrypted
    Put(file, 0x180, 0x400);
    Put(file, 0x1A0, EXEFS / 0x200);
    Put(file, 0x1A4, 2);
    file[0x20D] = 1; // The code is packed
    std::memcpy(file.data() + EXEFS, ".code", 5);
    Put(file, EXEFS + 12, static_cast<u32>(packed.size()));
    file.insert(file.end(), packed.begin(), packed.end());
    file.resize(0x1000);

    const auto path = std::filesystem::temp_directory_path() / "fusion3ds_code_test.cxi";
    const std::string name = path.string();
    REQUIRE(FileUtil::IOFile(name, "wb").WriteBytes(file.data(), file.size()) == file.size());
    ResultStatus result;
    {
        FileSys::NCCHContainer container(name);
        result = container.LoadSectionExeFS(".code", code);
    }
    std::filesystem::remove(path);
    return result;
}

} // Anonymous namespace

TEST_CASE("Damaged code of a game is recognized", "[core][file_sys]") {
    std::vector<u8> code;

    // Three letters, and a run that repeats them
    const std::vector<u8> good{0xFF, 0xFF, 0x00, 0x00, 'a', 'b', 'c', 0x10,
                               14,   0,    0,    8,    3,   0,   0,   0};
    REQUIRE(LoadCode(good, code) == ResultStatus::Success);
    CHECK(std::string_view(reinterpret_cast<const char*>(code.data()), code.size())
              .ends_with("abcabc"));

    // What it says about itself points outside it
    CHECK(LoadCode(std::vector<u8>(64, 0xA5), code) == ResultStatus::ErrorInvalidFormat);

    // It would need 4 GB of memory
    std::vector<u8> huge = good;
    std::memset(huge.data() + 12, 0xFF, 4);
    CHECK(LoadCode(huge, code) == ResultStatus::ErrorInvalidFormat);
}
